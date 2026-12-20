"""One program, naim-cli, runs the control node and the agent of a node."""
import json
import os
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


def free_port():
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


def wait_for(condition, text, seconds=40):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        try:
            if condition():
                return
        except (OSError, sqlite3.OperationalError):
            pass
        time.sleep(0.1)
    raise AssertionError(f"no {text} in {seconds} seconds")


with tempfile.TemporaryDirectory(prefix="naim-cli-node-") as folder:
    root = pathlib.Path(folder)
    # The test must not see or change the containers of this computer.
    docker = root / "bin" / "docker"
    docker.parent.mkdir()
    docker.write_text("#!/bin/sh\nexit 1\n")
    docker.chmod(0o755)
    (root / "computer").mkdir()
    peer_port = free_port()
    environment = {
        "PATH": f"{docker.parent}:/usr/sbin:/usr/bin:/sbin:/bin",
        "HOME": folder,
        # The installation must not write to the folders of this computer, also for root.
        "NAIM_INSTALL_ROOT": str(root / "computer"),
        "NAIM_HOSTD_PEER_PORT": str(peer_port),
        "NAIM_HOSTD_PEER_BIND_ADDRESS": "127.0.0.1",
        "NAIM_HOSTD_DISCOVERY_MODE": "off",
    }
    config = str(root / "config.toml")
    port = free_port()
    subprocess.run(
        [PROGRAM, "node", "install", "--role", "control,compute", "--node", "n1",
         "--listen-host", "127.0.0.1", "--listen-port", str(port),
         "--internal-listen-host", "127.0.0.1", "--config", config,
         "--state-root", str(root / "state"), "--log-root", str(root / "log"),
         "--storage-root", str(root / "storage"), "--systemd-dir", str(root / "units"),
         "--skip-systemctl"],
        env=environment, check=True, timeout=30, stdout=subprocess.DEVNULL)

    def query(sql):
        database = sqlite3.connect(f"file:{root}/state/controller.sqlite?mode=ro", uri=True)
        try:
            return database.execute(sql).fetchone()
        finally:
            database.close()

    def command(*arguments):
        return [PROGRAM, "node", "run", *arguments, "--config", config]

    processes = []
    log = open(root / "processes.log", "w+b")
    try:
        # The agent starts before the control node, and it must connect later.
        agent = subprocess.Popen(command(), env=environment, stdout=log, stderr=log)
        processes.append(agent)
        wait_for(lambda: b"report of the node failed" in (root / "processes.log").read_bytes(),
                 "report without a control node")
        control = subprocess.Popen(command("--role", "control"), env=environment, stdout=log,
                                   stderr=log)
        processes.append(control)

        def healthy():
            with urllib.request.urlopen(f"http://127.0.0.1:{port}/health", timeout=2) as answer:
                return json.load(answer)["status"] == "ok"

        wait_for(healthy, "answer of the control node")
        wait_for(lambda: query("SELECT 1 FROM registered_hosts WHERE node_name = 'n1' AND "
                               "session_state = 'connected'"), "connection of the node")
        wait_for(lambda: query("SELECT 1 FROM host_observations WHERE node_name = 'n1'"),
                 "report of the node")

        # The role of the installation goes with the report.
        wait_for(lambda: query("SELECT 1 FROM registered_hosts WHERE capabilities_json "
                               "LIKE '%\"declared_roles\":[\"compute\"]%'"), "roles of the node")

        second = subprocess.run(command(), env=environment, capture_output=True, text=True,
                                timeout=20)
        assert second.returncode == 1 and "another agent" in second.stderr, second

        with socket.create_connection(("127.0.0.1", peer_port), timeout=5):
            pass

        # An assignment for the update of the program writes this file. The agent
        # then ends its work and waits for the new container.
        marker = root / "state/hostd-state/control/hostd-self-update-scheduled-n1"
        marker.parent.mkdir(parents=True, exist_ok=True)
        marker.touch()
        wait_for(lambda: b"The update of this program starts" in
                 (root / "processes.log").read_bytes(), "end of the work before an update", 60)

        for process in (agent, control):
            assert process.poll() is None, "a process stopped without a signal"
            process.send_signal(signal.SIGTERM)
            assert process.wait(timeout=15) == 0, process.args
    except BaseException:
        log.seek(0)
        sys.stderr.buffer.write(log.read())
        raise
    finally:
        for process in processes:
            if process.poll() is None:
                process.kill()
                process.wait()
        log.close()
print("naim_cli_node=passed")
