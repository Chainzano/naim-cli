"""scripts/deploy/naim-node-record.py with a real control node of naim-cli."""
import pathlib
import signal
import socket
import sqlite3
import subprocess
import sys
import tempfile
import time
import urllib.request

PROGRAM = sys.argv[1]
SCRIPT = pathlib.Path(__file__).resolve().parents[1] / "scripts/deploy/naim-node-record.py"

# "docker exec" of the container naim-controller, without a container.
DOCKER = """#!/usr/bin/env python3
import os, sys
arguments = sys.argv[1:]
with open(os.environ["CALLS"], "a") as calls:
    calls.write(repr(arguments) + "\\n")
assert arguments.pop(0) == "exec"
if arguments[0] == "-e":
    assert arguments[1] in os.environ, "docker gives the variable no value"
    del arguments[:2]
assert arguments[:2] == ["naim-controller", "/runtime/bin/naim-cli"], arguments
places = {"/naim/state/controller.sqlite": os.environ["DATABASE"],
          "http://127.0.0.1:18080": os.environ["ADDRESS"]}
os.execv(os.environ["PROGRAM"], ["naim-cli"] + [places.get(item, item) for item in arguments[2:]])
"""


def free_port():
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


with tempfile.TemporaryDirectory(prefix="naim-node-record-") as folder:
    root = pathlib.Path(folder)
    docker = root / "bin/docker"
    docker.parent.mkdir()
    docker.write_text(DOCKER)
    docker.chmod(0o755)
    calls = root / "calls"
    database = root / "controller.sqlite"
    address = f"http://127.0.0.1:{free_port()}"
    environment = {"PATH": f"{docker.parent}:/usr/bin:/bin", "HOME": folder, "CALLS": str(calls),
                   "DATABASE": str(database), "ADDRESS": address, "PROGRAM": PROGRAM}

    def run(*arguments, timeout=60):
        with open(SCRIPT, encoding="utf-8") as source:
            return subprocess.run([sys.executable, "-", *arguments], stdin=source, timeout=timeout,
                                  env=environment, capture_output=True, text=True)

    def change(sql, *values):
        with sqlite3.connect(database, timeout=10) as connection:
            return connection.execute(sql, values).fetchall()

    def check_keys():
        keys = change("SELECT name, revoked_at FROM service_accounts")
        assert keys and all(revoked for _, revoked in keys), keys

    # Without a control node the program has a clear error.
    absent = run("onboard", "n1", "no")
    assert absent.returncode == 1 and "access key issue" in absent.stderr, absent
    assert "warning" not in absent.stderr, absent

    with open(root / "server.log", "w+b") as log:
        server = subprocess.Popen(
            [PROGRAM, "serve", "--db", str(database), "--artifacts-root", str(root / "artifacts"),
             "--listen-port", address.rsplit(":", 1)[1]], env=environment, stdout=log, stderr=log)
        try:
            for _ in range(200):
                try:
                    urllib.request.urlopen(address + "/health", timeout=2).close()
                    break
                except OSError:
                    assert server.poll() is None, "the control node stopped"
                    time.sleep(0.1)

            first = run("onboard", "n1", "no")
            assert first.returncode == 0 and first.stdout.strip(), first
            again = run("onboard", "n1", "yes")
            assert again.returncode == 0 and again.stdout.strip() not in ("", first.stdout.strip())

            change("UPDATE registered_hosts SET registration_state = 'registered', "
                   "onboarding_state = 'completed'")
            kept = run("onboard", "n1", "yes")
            assert kept.returncode == 0 and kept.stdout == "\n", kept
            lost_key = run("onboard", "n1", "no")
            assert lost_key.returncode == 0 and lost_key.stdout.strip(), lost_key

            waits = run("wait", "n1", "0")
            assert waits.returncode == 1 and "n1 is not connected" in waits.stderr, waits
            assert "session_state" in waits.stderr, waits
            # The record of a node whose agent went away keeps its states.
            def seen(seconds_ago, report_seconds_ago):
                change("UPDATE registered_hosts SET registration_state = 'registered', "
                       "onboarding_state = 'completed', session_state = 'connected', "
                       "derived_role = 'compute', last_heartbeat_at = datetime('now', ?), "
                       "last_inventory_scan_at = datetime('now', ?)",
                       f"-{seconds_ago} seconds", f"-{report_seconds_ago} seconds")

            agent_start = time.strftime("%Y-%m-%dT%H:%M:%S.123456789Z",
                                        time.gmtime(time.time() - 60))
            seen(600, 600)
            gone = run("wait", "n1", "0")
            assert gone.returncode == 1 and "wrong: last_heartbeat_at;" in gone.stderr, gone
            seen(5, 600)
            live = run("wait", "n1", "0")
            assert live.returncode == 0 and '"session_state": "connected"' in live.stdout, live
            old_report = run("wait", "n1", "0", agent_start)
            assert old_report.returncode == 1, old_report
            assert "wrong: last_inventory_scan_at;" in old_report.stderr, old_report
            seen(5, 10)
            new_report = run("wait", "n1", "0", agent_start)
            assert new_report.returncode == 0, new_report
            unknown = run("wait", "n2", "0")
            assert unknown.returncode == 1 and "n2 is not connected" in unknown.stderr, unknown
            check_keys()

            # A stopped program also revokes its key.
            seen(600, 600)
            with open(SCRIPT, encoding="utf-8") as source:
                stopped = subprocess.Popen([sys.executable, "-", "wait", "n1", "60"], stdin=source,
                                           env=environment, stdout=subprocess.DEVNULL,
                                           stderr=subprocess.DEVNULL)
            time.sleep(3)
            stopped.send_signal(signal.SIGTERM)
            assert stopped.wait(timeout=20) != 0
            check_keys()
            # Docker gets only the name of the variable with the key.
            text = calls.read_text()
            assert "NAIM_CONTROLLER_BEARER_TOKEN'" in text and "BEARER_TOKEN=" not in text
        except BaseException:
            log.seek(0)
            sys.stderr.buffer.write(log.read())
            raise
        finally:
            server.kill()
            server.wait()
print("node_record_script=passed")
