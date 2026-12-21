"""Use the CLI to register a second key, sign in with it and revoke it."""
import json
import os
from pathlib import Path
import secrets
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(os.environ["NAIM_SHARE_DIR"]) / "tests"))
from controller_fixture import ControllerFixture  # noqa: E402


def check(program, controller, home):
    env = {"HOME": str(home), "PATH": os.environ["PATH"],
           "NAIM_CONTROLLER": f"http://127.0.0.1:{controller.port}"}

    askpass = home / "askpass"
    askpass.write_text('#!/bin/sh\nprintf "%s\\n" "$NAIM_TEST_KEY_PASSPHRASE"\n')
    askpass.chmod(0o700)

    def run(*args, denied=False, passphrase=""):
        command_env = env if not passphrase else {
            **env, "SSH_ASKPASS": str(askpass), "SSH_ASKPASS_REQUIRE": "force",
            "NAIM_TEST_KEY_PASSPHRASE": passphrase,
        }
        result = subprocess.run([program, "--output", "json", *args], env=command_env,
                                text=True, capture_output=True, timeout=30)
        if denied:
            if result.returncode != 1:
                raise AssertionError(f"{args[0]} expected refusal, got {result.returncode}")
            return
        if result.returncode:
            raise AssertionError(f"{args[0]} failed: {result.stderr}")
        return json.loads(result.stdout)

    def key(name, *options, passphrase=""):
        path = home / name
        subprocess.run(["ssh-keygen", "-q", "-N", passphrase, "-f", path, *options],
                       check=True, env=env)
        return path, path.with_suffix(".pub").read_text().strip()

    first, public = key("first", "-t", "ed25519")
    status, _, _ = controller.request("viewer", "POST", "/api/v1/auth/ssh-keys",
                                      json.dumps({"public_key": public, "label": "first"}))
    if status != 200:
        raise AssertionError(f"cannot register the initial key: {status}")
    run("login", "viewer", "--ssh-key", first)
    for label, key_format, passphrase in (
        ("pkcs8", "PKCS8", ""), ("encrypted-pem", "PEM", secrets.token_urlsafe(18)),
    ):
        private, public = key(label, "-t", "rsa", "-m", key_format, passphrase=passphrase)
        private.with_suffix(".pub").unlink()
        added = run("access", "ssh-keys", "add", "--public-key", public, "--label", label)
        run("login", "viewer", "--ssh-key", private, passphrase=passphrase)
        if private.with_suffix(".pub").exists():
            raise AssertionError("CLI wrote a public sidecar next to the input key")
        run("access", "invites", "list", denied=True)
        run("access", "ssh-keys", "delete", str(added["ssh_key"]["id"]))
        run("access", "me", denied=True)
        run("login", "viewer", "--ssh-key", private, denied=True, passphrase=passphrase)
        run("login", "viewer", "--ssh-key", first)


with tempfile.TemporaryDirectory() as work:
    with ControllerFixture(sys.argv[1], work, init_command=("db", "init")) as node:
        check(sys.argv[1], node, Path(work))
