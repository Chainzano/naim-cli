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


def verify_cache(cli, root, controller, key, ids, first, second):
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
    settings = dict(
        image="sha256:" + "1" * 64, runtime=str(driver), devices=[0], state_dir=str(state),
        reserve_mib=512, idle_seconds=60,
        library=dict(controller=controller, access_key_file=str(key_path), sync_seconds=60,
                     max_cache_bytes=4 * CHUNK_BYTES, cache_dir=str(cache)),
        models=[dict(id="one", library_id=ids["one.gguf"], sha256=first_hash, vram_mib=1024),
                dict(id="two", library_id=ids["two.gguf"], sha256=second_hash, vram_mib=1024)],
    )
    config = root / "config.json"
    config.write_text(json.dumps(settings))
    command = [cli, "nodes", "compute", "--config", str(config), "--device", "0", "--action"]

    def invoke(action, *args, fail=False):
        result = subprocess.run(command + [action, *args], stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, text=True, timeout=30)
        if fail:
            check(result.returncode != 0, f"{action} accepted an invalid request")
            return None
        check(result.returncode == 0, f"{action} failed: {result.stderr}")
        return json.loads(result.stdout)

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

    model_path.chmod(0o600)
    model_path.write_bytes(b"X" + first[1:])
    check(invoke("fetch", "--model", "one")["downloaded"], "corruption did not trigger a download")
    check(model_path.read_bytes() == first, "cache repair produced different model bytes")
    check(not invoke("fetch", "--model", "one")["downloaded"], "cache hit downloaded model again")

    settings["library"]["max_cache_bytes"] = len(first)
    config.write_text(json.dumps(settings))
    invoke("fetch", "--model", "two", fail=True)
    check(model_path.read_bytes() == first, "quota refusal changed an existing cache entry")
    check(not (cache / (second_hash + ".gguf")).exists(), "quota refusal published a model")
    settings["library"]["max_cache_bytes"] = 4 * CHUNK_BYTES
    config.write_text(json.dumps(settings))
    check(invoke("fetch", "--model", "two")["downloaded"], "second model was not downloaded")
    check((cache / (second_hash + ".gguf")).read_bytes() == second, "second cached model is incorrect")
    (root / "models" / "two.gguf").unlink()
    check(invoke("sync")["catalog"] == ["one"], "removed model remained in the catalog")


def verify_retry(cli, root, controller, key, ids, first, second):
    # Fail the second chunk once. Only a retry at the same offset can proceed.
    failed = []

    class Proxy(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def do_GET(self):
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
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

    with HTTPServer(("127.0.0.1", 0), Proxy) as server:
        thread = threading.Thread(target=server.serve_forever)
        thread.start()
        try:
            address = f"http://127.0.0.1:{server.server_port}"
            verify_cache(cli, root, address, key, ids, first, second)
            check(len(failed) == 2 and failed[0] == failed[1], "wrong retry offset")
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
        env = dict(os.environ, NAIM_NODE_MODEL_LIBRARY_ROOTS=str(models),
                   NAIM_MODEL_EXPORT_ROOT=str(models))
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
                      "library did not mark the two GGUF files exportable")
                ids = {item["name"]: item["id"] for item in entries}
                check(ids.keys() == {"one.gguf", "two.gguf"}, "controller fixture must contain two GGUFs")
                verify_export(controller, key, ids["one.gguf"], first)
                verify_retry(cli, root, controller, key, ids, first, second)
            finally:
                proc.terminate()
                try:
                    proc.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()


if __name__ == "__main__":
    main()
