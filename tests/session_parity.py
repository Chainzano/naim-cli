"""Check personal CLI sessions, key changes, registration and account recovery."""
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

    if os.name == "nt":
        env.update(SystemRoot=os.environ["SystemRoot"], ProgramData=os.environ["ProgramData"],
                   TEMP=str(home), TMP=str(home))
        askpass = Path(program).with_name("naim-cli-tests.exe")
    else:
        askpass = home / "askpass"
        askpass.write_text('#!/bin/sh\nprintf "%s\\n" "$NAIM_TEST_KEY_PASSPHRASE"\n')
        askpass.chmod(0o700)

    def run(*args, denied=False, passphrase="", stdin=None):
        command_env = env if not passphrase else {
            **env, "SSH_ASKPASS": str(askpass), "SSH_ASKPASS_REQUIRE": "force",
            "NAIM_TEST_KEY_PASSPHRASE": passphrase,
        }
        result = subprocess.run([program, "--output", "json", *args], env=command_env,
                                input=stdin, text=True, capture_output=True, timeout=30)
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

    def invite(path, issuer=controller):
        status, _, body = issuer.request("admin", "POST", path)
        if status != 200:
            raise AssertionError(f"cannot issue an invitation: {status}")
        return json.loads(body)["invite"]["token"] + "\n"

    private, _ = key("registration", "-t", "ed25519")
    registration = invite("/api/v1/auth/invites")
    run("register", "new-user", "--ssh-key", private, stdin=registration)
    user = run("access", "me")["user"]
    if user["username"] != "new-user" or user["role"] != "user":
        raise AssertionError("registration did not sign in as the new user")
    run("register", "other-user", "--ssh-key", private, stdin=registration, denied=True)

    recovered, _ = key("recovery", "-t", "ed25519")
    recovery = invite(f"/api/v1/auth/users/{user['id']}/recovery-invite")
    run("register", "other-user", "--ssh-key", recovered, stdin=recovery, denied=True)
    run("register", "new-user", "--ssh-key", recovered, stdin=recovery)
    account = run("access", "me")["user"]
    if account["id"] != user["id"] or account["role"] != user["role"]:
        raise AssertionError("recovery changed the account or its role")
    run("login", "new-user", "--ssh-key", private)

    # The same name and device key can belong to independent local accounts.
    original = env["NAIM_CONTROLLER"]
    with tempfile.TemporaryDirectory() as second_home:
        with ControllerFixture(program, second_home, init_command=("db", "init")) as other:
            env["NAIM_CONTROLLER"] = f"http://127.0.0.1:{other.port}"
            run("access", "me", denied=True)
            run("login", "new-user", "--ssh-key", private, denied=True)
            run("register", "new-user", "--ssh-key", private,
                stdin=invite("/api/v1/auth/invites", other))
            keys = run("access", "ssh-keys", "list")["items"]
            if len(keys) != 1:
                raise AssertionError("the second controller inherited another key")
            run("access", "ssh-keys", "delete", str(keys[0]["id"]))
            run("access", "me", denied=True)
            run("login", "new-user", "--ssh-key", private, denied=True)
    env["NAIM_CONTROLLER"] = original
    if run("access", "me")["user"]["id"] != user["id"]:
        raise AssertionError("revocation on another controller ended the original session")
    run("login", "new-user", "--ssh-key", private)


with tempfile.TemporaryDirectory() as work:
    with ControllerFixture(sys.argv[1], work, init_command=("db", "init")) as node:
        check(sys.argv[1], node, Path(work))
