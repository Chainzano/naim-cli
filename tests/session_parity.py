"""Use the CLI to register a second key, sign in with it and revoke it."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(os.environ["NAIM_SHARE_DIR"]) / "tests"))
from controller_fixture import ControllerFixture  # noqa: E402


def check(program, controller, home):
    env = {"HOME": str(home), "PATH": os.environ["PATH"],
           "NAIM_CONTROLLER": f"http://127.0.0.1:{controller.port}"}

    def run(*args, denied=False):
        result = subprocess.run([program, "--output", "json", *args], env=env,
                                text=True, capture_output=True, timeout=30)
        if denied:
            if result.returncode != 1:
                raise AssertionError(f"{args[0]} expected refusal, got {result.returncode}")
            return
        if result.returncode:
            raise AssertionError(f"{args[0]} failed: {result.stderr}")
        return json.loads(result.stdout)

    def key(name):
        path = home / name
        subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", path],
                       check=True, env=env)
        return str(path), path.with_suffix(".pub").read_text().strip()

    first, public = key("first")
    second, extra = key("second")
    status, _, _ = controller.request("viewer", "POST", "/api/v1/auth/ssh-keys",
                                      json.dumps({"public_key": public, "label": "first"}))
    if status != 200:
        raise AssertionError(f"cannot register the initial key: {status}")
    run("login", "viewer", "--ssh-key", first)
    added = run("access", "ssh-keys", "add", "--public-key", extra, "--label", "second")
    run("login", "viewer", "--ssh-key", second)
    run("access", "invites", "list", denied=True)
    run("access", "ssh-keys", "delete", str(added["ssh_key"]["id"]))
    run("access", "me", denied=True)
    run("login", "viewer", "--ssh-key", second, denied=True)
    run("login", "viewer", "--ssh-key", first)


with tempfile.TemporaryDirectory() as work:
    with ControllerFixture(sys.argv[1], work, init_command=("db", "init")) as node:
        check(sys.argv[1], node, Path(work))
