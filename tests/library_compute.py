#!/usr/bin/env python3
"""Exercise the local compute catalog and cache through a real NAIM controller."""

import base64
import concurrent.futures
import hashlib
from http.server import BaseHTTPRequestHandler, HTTPServer
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import threading
import time
from urllib.error import HTTPError, URLError
from urllib.parse import urlencode
from urllib.request import Request, urlopen


CHUNK_BYTES = 1024 * 1024


def check(condition, reason):
    if not condition:
        raise RuntimeError(reason)


def free_port():
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


def request(controller, route, key=None, **query):
    url = controller + route
    if query:
        url += "?" + urlencode(query)
    headers = {"Authorization": "Bearer " + key} if key else {}
    with urlopen(Request(url, headers=headers), timeout=10) as response:
        return json.load(response)


def expect_http_error(statuses, controller, route, key=None, **query):
    try:
        request(controller, route, key, **query)
    except HTTPError as error:
        check(error.code in statuses, f"{route} returned {error.code}, expected {statuses}")
    else:
        raise RuntimeError(f"{route} accepted an unauthorized or invalid request")


def wait_ready(proc, controller, log):
    deadline = time.monotonic() + 15
    while time.monotonic() < deadline:
        if proc.poll() is not None:
            raise RuntimeError(f"controller exited during startup, see {log}")
        try:
            if request(controller, "/health")["status"] == "ok":
                return
        except (URLError, TimeoutError):
            pass
        time.sleep(0.1)
    raise RuntimeError(f"controller did not become ready, see {log}")


def fixture_files(models):
    # The cache treats GGUF as data. Use a lightweight file that spans three chunks
    # to exercise the NAIM API without starting an inference runtime.
    one = b"GGUF" + bytes(range(251)) * ((2 * CHUNK_BYTES + 701) // 251)
    two = b"GGUF" + b"second-model"
    (models / "one.gguf").write_bytes(one)
    (models / "two.gguf").write_bytes(two)
    return one, two


def verify_export(controller, key, model_id, data):
    route = "/api/v1/model-library/export"
    expect_http_error({401, 403}, controller, route, model_id=model_id, offset=0)
    expect_http_error({400, 404}, controller, route, key, model_id="model-" + "0" * 64, offset=0)
    expect_http_error({416}, controller, route, key, model_id=model_id, offset=len(data) + 1)
    output = bytearray()
    while len(output) < len(data):
        offset = len(output)
        reply = request(controller, route, key, model_id=model_id, offset=offset)
        check(reply["offset"] == offset and reply["size_bytes"] == len(data), "wrong chunk bounds")
        check(reply["model_id"] == model_id, "wrong chunk model ID")
        part = base64.b64decode(reply["data_base64"], validate=True)
        check(len(part) == min(CHUNK_BYTES, len(data) - offset), "wrong chunk length")
        output.extend(part)
    check(output == data, "exported model does not match the library file")


def compute_commands(root):
    scripts = root / "commands"
    scripts.mkdir()
    state = root / "container.json"
    commands = {
        "nvidia-smi": """#!/bin/sh
case "$2" in
  --query-gpu=index,*) echo '0, 8192, 4096, 4096, 0, 40' ;;
  --query-gpu=uuid,name) echo 'GPU-12345678-0000-0000-0000-123456789abc, Test GPU' ;;
  *) exit 2 ;;
esac
""",
        "docker": """#!/usr/bin/env python3
import json
import os
from pathlib import Path
import sys

state = Path(os.environ["NAIM_TEST_CONTAINER"])
args = sys.argv[1:]
if args[0] == "ps":
    if state.exists():
        print("a" * 64)
elif args[0] == "inspect":
    print(json.loads(state.read_text())["source"])
elif args[0] == "run":
    model = next(arg.removeprefix("NAIM_MODEL_ID=") for arg in args
                 if arg.startswith("NAIM_MODEL_ID="))
    if args[args.index("--entrypoint") + 1] == "python3":
        mount = next(arg for arg in args if "dst=/opt/naim-model," in arg)
        source = mount.split("src=", 1)[1].split(",", 1)[0]
        assert Path(source).is_dir() and len(list(Path(source).glob("*.safetensors"))) == 2
        assert args[args.index("--network") + 1] == "none"
        assert args[args.index("--tmpfs") + 1] == "/tmp:rw,exec,nosuid,nodev,size=1g"
        assert mount.endswith(",readonly") and "--read-only" in args
        assert "--user" in args
    else:
        mount = next(arg for arg in args if f"dst=/opt/rc-naim/{model}.gguf," in arg)
        source = mount.split("src=", 1)[1].split(",", 1)[0]
        assert Path(source).is_file()
        assert "noexec" in args[args.index("--tmpfs") + 1]
    state.write_text(json.dumps(dict(model=model, source=source)))
    print("a" * 64)
elif args[0] == "exec" and args[-1] == "--health":
    print(json.loads(state.read_text())["model"])
elif args[0] == "exec" and args[-1] == "--complete-json":
    assert sys.stdin.read() == "test prompt"
    option = args[args.index("--env") + 1]
    assert option.startswith("NAIM_MAX_TOKENS=")
    maximum = int(option.split("=", 1)[1])
    assert 1 <= maximum <= 32
    tokens = json.loads(os.environ["NAIM_TEST_TOKENS"]) if "NAIM_TEST_TOKENS" in os.environ else maximum
    print(json.dumps(dict(output="test result\\n", completion_tokens=tokens)))
    print("NAIM_GPU completion_tokens=1", file=sys.stderr)
elif args[0] == "rm":
    state.unlink()
else:
    raise RuntimeError("Unexpected compute command")
""",
    }
    for name, script in commands.items():
        path = scripts / name
        path.write_text(script)
        path.chmod(0o700)
    env = dict(os.environ, PATH=str(scripts) + ":" + os.environ["PATH"],
               NAIM_TEST_CONTAINER=str(state))
    return env, state


def verify_cache(cli, root, controller, key, ids, first, second, condition):
    cache = root / "cache"
    cache.mkdir(mode=0o700)
    state = root / "state"
    state.mkdir(mode=0o700)
    driver = root / "driver.cjs"
    driver.touch()
    key_path = root / "access.key"
    key_path.write_text(key + "\n")
    first_hash = hashlib.sha256(first).hexdigest()
    second_hash = hashlib.sha256(second).hexdigest()
    env, container = compute_commands(root)
    settings = dict(
        image="sha256:" + "1" * 64, runtime=str(driver), devices=[0], state_dir=str(state),
        reserve_mib=512, idle_seconds=60, max_tokens=12,
        library=dict(controller=controller, access_key_file=str(key_path), sync_seconds=60, offline_seconds=120,
                     max_cache_bytes=4 * CHUNK_BYTES, cache_dir=str(cache)),
        models=[dict(id="one", library_id=ids["one.gguf"], sha256=first_hash, vram_mib=1024),
                dict(id="two", library_id=ids["two.gguf"], sha256=second_hash, vram_mib=1024)],
    )
    config = root / "config.json"
    config.write_text(json.dumps(settings))
    command = [cli, "nodes", "compute", "--config", str(config), "--device", "0", "--action"]

    def invoke(action, *args, fail=False, raw=False):
        result = subprocess.run(command + [action, *args], stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, text=True, timeout=30, env=env,
                                input="test prompt")
        if fail:
            check(result.returncode != 0, f"{action} accepted an invalid request")
            return None
        check(result.returncode == 0, f"{action} failed: {result.stderr}")
        return result.stdout if raw else json.loads(result.stdout)

    check(set(invoke("sync")["catalog"]) == {"one", "two"}, "wrong synchronized catalog")
    invoke("fetch", "--model", "absent", fail=True)
    settings["models"][1]["sha256"] = "2" * 64
    config.write_text(json.dumps(settings))
    invoke("fetch", "--model", "two", fail=True)
    check(not (cache / ("2" * 64 + ".gguf")).exists(), "invalid model was published")
    settings["models"][1]["sha256"] = second_hash
    config.write_text(json.dumps(settings))

    model_path = cache / (first_hash + ".gguf")
    with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
        tasks = [pool.submit(invoke, "fetch", "--model", "one") for _ in range(2)]
        answers = [task.result() for task in tasks]
    check(sorted(answer["downloaded"] for answer in answers) == [False, True],
          "simultaneous fetches did not share one verified download")
    check(model_path.read_bytes() == first, "first cached model is incorrect")

    report = invoke("infer", "--model", "one", "--output", "json")
    check(report == dict(output="test result\n", completion_tokens=12), "wrong metered output")
    for value in ("0", "13", "true", '"12"'):
        env["NAIM_TEST_TOKENS"] = value
        invoke("infer", "--model", "one", "--output", "json", fail=True)
        check(not container.exists(), "inference retained the runtime after invalid consumption")
    del env["NAIM_TEST_TOKENS"]
    model_path.chmod(0o600)
    model_path.write_bytes(b"X" + first[1:])
    check(invoke("fetch", "--model", "one")["downloaded"], "corruption did not trigger a download")
    check(model_path.read_bytes() == first, "cache repair produced different model bytes")
    check(not invoke("fetch", "--model", "one")["downloaded"], "cache hit downloaded model again")

    settings["library"]["max_cache_bytes"] = len(first)
    config.write_text(json.dumps(settings))
    second_path = cache / (second_hash + ".gguf")
    container.write_text(json.dumps(dict(source=str(model_path))))
    invoke("fetch", "--model", "two", fail=True)
    check(model_path.read_bytes() == first, "cache cleanup removed a mounted model")
    check(not second_path.exists(), "quota refusal published a model")
    container.unlink()
    check(invoke("fetch", "--model", "two")["evicted"] == 1, "cache did not evict unused model")
    check(not model_path.exists() and second_path.read_bytes() == second, "incorrect eviction")
    settings["library"]["max_cache_bytes"] = 4 * CHUNK_BYTES
    config.write_text(json.dumps(settings))
    check(invoke("fetch", "--model", "one")["downloaded"], "evicted model did not download")

    # Unreachable and explicitly unavailable controllers allow cached work only.
    condition[0] = "unavailable"
    check(invoke("sync") == dict(catalog=["one", "two"], offline=True), "offline snapshot lost")
    condition[0] = "disconnect"
    check(invoke("inventory")["offline"], "inventory did not report outage")
    second_path.unlink()
    check(invoke("sync") == dict(catalog=["one"], offline=True), "offline cache miss offered")
    invoke("fetch", "--model", "two", fail=True)
    check(not invoke("fetch", "--model", "one")["downloaded"], "offline fetch downloaded")
    check(invoke("infer", "--model", "one", raw=True) == "test result\n", "cold offline inference failed")
    check(invoke("infer", "--model", "one", raw=True) == "test result\n", "warm offline inference failed")
    model_path.chmod(0o600)
    model_path.write_bytes(b"X" + first[1:])
    invoke("infer", "--model", "one", fail=True)
    model_path.write_bytes(first)
    invoke("unload", raw=True)

    # A config or key change cannot reuse the previous authorization snapshot.
    settings["library"]["max_cache_bytes"] -= 1
    config.write_text(json.dumps(settings))
    invoke("fetch", "--model", "one", fail=True)
    settings["library"]["max_cache_bytes"] += 1
    config.write_text(json.dumps(settings))
    key_path.write_text(key + "changed\n")
    invoke("fetch", "--model", "one", fail=True)
    key_path.write_text(key + "\n")

    # A known denial invalidates the snapshot, including for a subsequent outage.
    condition[0] = "denied"
    invoke("fetch", "--model", "one", fail=True)
    condition[0] = "disconnect"
    invoke("fetch", "--model", "one", fail=True)
    check(invoke("inventory")["catalog"] == [], "invalidated snapshot offered a model")

    condition[0] = "online"
    check(not invoke("sync")["offline"], "library did not recover")
    snapshot = state / "library-snapshot.json"
    value = json.loads(snapshot.read_text())
    value["updated_ms"] -= 121_000
    value["checked_ms"] -= 121_000
    snapshot.write_text(json.dumps(value))
    condition[0] = "disconnect"
    invoke("fetch", "--model", "one", fail=True)
    condition[0] = "online"

    (root / "models" / "two.gguf").unlink()
    check(invoke("sync")["catalog"] == ["one"], "removed model remained in the catalog")


def fixture_bundle(path):
    path.mkdir(parents=True)
    data = {"config.json": b'{"model_type":"llama"}',
            "model-00001-of-00002.safetensors": b"test weights one",
            "model-00002-of-00002.safetensors": b"test weights two",
            "model.safetensors.index.json": json.dumps({"weight_map": {
                "layer.one": "model-00001-of-00002.safetensors",
                "layer.two": "model-00002-of-00002.safetensors"}}).encode(),
            "tokenizer.json": b'{"added_tokens":[]}'}
    records = []
    for name, body in sorted(data.items()):
        (path / name).write_bytes(body)
        records.append(dict(name=name, size_bytes=len(body), sha256=hashlib.sha256(body).hexdigest()))
    manifest = json.dumps(dict(files=records, version=1), separators=(",", ":"), sort_keys=True).encode()
    (path / ".naim-bundle.json").write_bytes(manifest)
    return data, hashlib.sha256(manifest).hexdigest()


def verify_bundle(cli, root, controller, key, bundle_id, bundle, condition):
    root.mkdir()
    data, digest = bundle
    cache, state = root / "cache", root / "state"
    cache.mkdir()
    state.mkdir()
    driver = root / "driver.py"
    driver.touch()
    credential = root / "access.key"
    credential.write_text(key + "\n")
    env, container = compute_commands(root)
    config = root / "compute.json"
    settings = dict(
        engine="vllm", image="sha256:" + "1" * 64, runtime=str(driver),
        devices=[0], state_dir=str(state), reserve_mib=512, idle_seconds=60,
        library=dict(controller=controller, access_key_file=str(credential), sync_seconds=10,
                     offline_seconds=120, max_cache_bytes=4 * CHUNK_BYTES, cache_dir=str(cache)),
        models=[dict(id="bundle", library_id=bundle_id, bundle_sha256=digest, vram_mib=1024)],
    )
    command = [cli, "nodes", "compute", "--config", str(config), "--device", "0", "--action"]

    def invoke(action, *args, refuse=False, raw=False):
        config.write_text(json.dumps(settings))
        answer = subprocess.run(command + [action, *args], input="test prompt",
                                env=env, capture_output=True, text=True, timeout=30)
        if refuse:
            check(answer.returncode != 0, f"{action} accepted an invalid bundle")
            return None
        check(answer.returncode == 0, f"{action} failed for bundle: {answer.stderr}")
        if action == "unload":
            return None
        return answer.stdout if raw else json.loads(answer.stdout)

    check(invoke("sync") == dict(catalog=["bundle"], offline=False), "bundle missing from catalog")
    settings["models"][0]["bundle_sha256"] = "0" * 64
    check(invoke("sync")["catalog"] == [], "wrong manifest pin admitted")
    settings["models"][0]["bundle_sha256"] = digest
    check(invoke("fetch", "--model", "bundle")["downloaded"], "bundle did not download")
    path = cache / ("bundle-" + digest)
    for name, body in data.items():
        check((path / name).read_bytes() == body, f"cache file differs: {name}")
    condition[0] = "unavailable"
    try:
        check(invoke("sync") == dict(catalog=["bundle"], offline=True), "bundle absent offline")
        check(invoke("infer", "--model", "bundle", raw=True) == "test result\n",
              "offline bundle did not reach vLLM launcher")
        report = invoke("infer", "--model", "bundle", "--output", "json")
        check(report == dict(output="test result\n", completion_tokens=32), "wrong vLLM consumption")
        check(container.exists(), "test vLLM container was not retained")
        invoke("unload")
        corrupt = path / next(name for name in data if name.endswith(".safetensors"))
        corrupt.chmod(0o600)
        original = corrupt.read_bytes()
        corrupt.write_bytes(b"X" + original[1:])
        invoke("infer", "--model", "bundle", refuse=True)
        check(not container.exists(), "corrupt file reached vLLM launcher")
    finally:
        condition[0] = "online"


def verify_retry(cli, root, controller, key, ids, first, second, bundle):
    # Fail the second chunk once. Only a retry at the same offset can proceed.
    failed = []
    condition = ["online"]

    class Proxy(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def do_GET(self):
            if condition[0] == "disconnect":
                self.close_connection = True
                return
            if condition[0] == "unavailable":
                self.send_error(503)
                return
            if condition[0] == "denied":
                self.send_error(403)
                return
            if not failed and f"offset={CHUNK_BYTES}" in self.path:
                failed.append(self.path)
                self.send_error(500)
                return
            if len(failed) == 1 and "/export?" in self.path:
                failed.append(self.path)
            req = Request(controller + self.path, headers={"Authorization": "Bearer " + key})
            try:
                response = urlopen(req, timeout=10)
            except HTTPError as error:
                response = error
            with response:
                body = response.read()
                self.send_response(response.status)
                self.send_header("Content-Type", response.headers.get("Content-Type", "application/json"))
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

    with HTTPServer(("127.0.0.1", 0), Proxy) as server:
        thread = threading.Thread(target=server.serve_forever)
        thread.start()
        try:
            address = f"http://127.0.0.1:{server.server_port}"
            verify_cache(cli, root, address, key, ids, first, second, condition)
            check(len(failed) == 2 and failed[0] == failed[1], "wrong retry offset")
            verify_bundle(cli, root / "bundle-test", address, key, ids["bundle"], bundle, condition)
        finally:
            server.shutdown()
            thread.join()


def main():
    cli = str(Path(sys.argv[1]).resolve())
    os.umask(0o077)
    with tempfile.TemporaryDirectory(prefix="naim-library-compute-") as directory:
        root = Path(directory)
        models = root / "models"
        models.mkdir()
        first, second = fixture_files(models)
        bundles = root / "bundles"
        bundle = fixture_bundle(bundles / "bundle")
        db = str(root / "controller.sqlite")
        subprocess.run([cli, "db", "init", "--db", db], check=True, stdout=subprocess.DEVNULL,
                       timeout=20)
        account = subprocess.check_output(
            [cli, "access", "key", "issue", "--db", db, "--name", "cache-fixture",
             "--scopes", "controller:read", "--expires-in-sec", "600"], text=True, timeout=20
        )
        key = json.loads(account)["secret"]
        port = free_port()
        controller = f"http://127.0.0.1:{port}"
        env = dict(os.environ, NAIM_NODE_MODEL_LIBRARY_ROOTS=os.pathsep.join(map(str, (models, bundles))),
                   NAIM_MODEL_EXPORT_ROOT=str(models), NAIM_MODEL_BUNDLE_EXPORT_ROOT=str(bundles))
        log_path = root / "controller.log"
        with log_path.open("wb") as stream:
            proc = subprocess.Popen(
                [cli, "serve", "--db", db, "--artifacts-root", str(root / "artifacts"),
                 "--listen-host", "127.0.0.1", "--listen-port", str(port)],
                stdout=stream, stderr=stream, env=env,
            )
            try:
                wait_ready(proc, controller, log_path)
                entries = request(controller, "/api/v1/model-library", key)["items"]
                check(all(item.get("compute_export") is True for item in entries),
                      "library did not mark the allowed GGUF files and bundle exportable")
                ids = {item["name"]: item["id"] for item in entries}
                check(ids.keys() == {"one.gguf", "two.gguf", "bundle"}, "unexpected library contents")
                verify_export(controller, key, ids["one.gguf"], first)
                verify_retry(cli, root, controller, key, ids, first, second, bundle)
            finally:
                proc.terminate()
                try:
                    proc.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()


if __name__ == "__main__":
    main()
