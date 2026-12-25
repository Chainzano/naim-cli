#!/usr/bin/env python3
"""A live process of `naim-cli mcp serve --stdio` next to a real control node."""
import argparse
import csv
import json
import os
from pathlib import Path
import socket
import subprocess
import tempfile
import time

from mcp_access_keys import control_node, issue_key

META = {"io.modelcontextprotocol/protocolVersion": "2026-07-28",
        "io.modelcontextprotocol/clientCapabilities": {}}


def request(number, method, **params):
    return {"jsonrpc": "2.0", "id": number, "method": method, "params": params}


def call(number, tool, **arguments):
    return request(number, "tools/call", name=tool, arguments=arguments)


class Program:
    def __init__(self, binary, address, folder):
        self.command = [binary, "--controller", address, "mcp", "serve", "--stdio"]
        self.environment = {"PATH": "/usr/bin:/bin", "HOME": folder}
        if os.name == "nt":
            self.environment.update(PATH=os.environ["PATH"], SystemRoot=os.environ["SystemRoot"],
                                    TEMP=folder, TMP=folder)

    def run(self, text, *options, **environment):
        return subprocess.run([*self.command, *options], input=text, capture_output=True,
                              text=True, timeout=60, env={**self.environment, **environment})

    def answers(self, messages, *options, **environment):
        """Sends one message in each line. Each line of the output must be an answer."""
        done = self.run("\n".join(map(json.dumps, messages)), *options, **environment)
        assert done.returncode == 0, done
        return {answer["id"]: answer for answer in map(json.loads, done.stdout.splitlines())}


def check_requests(program, secret):
    messages = [
        request(1, "initialize", protocolVersion="2025-06-18", capabilities={},
                clientInfo={"name": "test", "version": "1"}),
        {"jsonrpc": "2.0", "method": "notifications/initialized"},
        request("list", "tools/list"),
        call(2, "naim_read", operation="planes.list", arguments={}),
        call(3, "naim_read", operation="knowledge.graph.overview", arguments={}),
        request(4, "server/discover", _meta=META),
        call(6, "naim_read", operation="planes.list", arguments={"query": {"nod": "a"}}),
        request(5, "ping", text="\u0436" * 1000),
    ]
    answers = program.answers(messages, NAIM_CONTROLLER_BEARER_TOKEN=secret)
    assert set(answers) == {1, "list", 2, 3, 4, 5, 6}, answers
    assert answers[1]["result"]["protocolVersion"] == "2025-06-18"
    assert len(answers["list"]["result"]["tools"]) == 4
    assert answers[2]["result"]["isError"] is False, answers[2]
    assert answers[2]["result"]["structuredContent"]["operation"] == "planes.list"
    assert answers[3]["result"]["isError"] is True, "a key used a module without a permission"
    wrong = answers[6]["result"]
    assert wrong["isError"] is True and "'nod'" in wrong["content"][0]["text"], wrong
    assert "2026-07-28" in answers[4]["result"]["supportedVersions"]


def check_keys(program, secret, folder):
    plane_list = [call(1, "naim_read", operation="planes.list", arguments={})]
    key_file = Path(folder, "key")
    key_file.write_text(secret + "\n")
    if os.name == "nt":
        identity = subprocess.check_output(["whoami", "/user", "/fo", "csv", "/nh"], text=True)
        sid = next(csv.reader([identity.strip()]))[1]
        subprocess.run(["icacls", key_file, "/inheritance:r", "/grant:r", f"*{sid}:(F)"], check=True)
    else:
        key_file.chmod(0o600)
    answer = program.answers(plane_list, "--key-file", str(key_file))[1]
    assert answer["result"]["isError"] is False, answer

    wrong = program.answers(plane_list, NAIM_CONTROLLER_BEARER_TOKEN="naim_mcp_wrong")[1]
    assert "refused the access key" in wrong["error"]["message"], wrong
    if os.name == "nt":
        subprocess.run(["icacls", key_file, "/grant", "*S-1-1-0:(R)"], check=True)
        permission_error = "Windows file permissions"
    else:
        key_file.chmod(0o640)
        permission_error = "chmod 600"
    readable = program.run("", "--key-file", str(key_file))
    assert readable.returncode != 0 and permission_error in readable.stderr, readable
    # A program without a key must not start: the client shows the reason.
    none = program.run("")
    assert none.returncode != 0 and not none.stdout and "access key" in none.stderr, none


def check_deep_message(program, secret):
    text = json.dumps(request(1, "ping")).replace("{}", "[" * 300000 + "]" * 300000)
    done = program.run(text, NAIM_CONTROLLER_BEARER_TOKEN=secret)
    assert done.returncode == 0, done.returncode
    assert json.loads(done.stdout)["error"]["code"] == -32600, done.stdout


def check_silent_controller(binary, secret, folder):
    """The program ends also when the controller never answers."""
    with socket.create_server(("127.0.0.1", 0)) as silent:
        program = Program(binary, f"http://127.0.0.1:{silent.getsockname()[1]}", folder)
        start = time.monotonic()
        answers = program.answers([call(number, "naim_discover") for number in range(20)],
                                  NAIM_CONTROLLER_BEARER_TOKEN=secret)
        assert 10 <= time.monotonic() - start < 20, time.monotonic() - start
    assert len(answers) == 20, answers
    assert all("stopped" in answer["error"]["message"] for answer in answers.values()), answers


def check_stopped_controller(binary, secret, folder):
    program = Program(binary, "http://127.0.0.1:9", folder)
    answers = program.answers([request(1, "tools/list"), call(2, "naim_discover")],
                              NAIM_CONTROLLER_BEARER_TOKEN=secret)
    assert "result" in answers[1] and answers[2]["error"]["code"] == -32603, answers


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", required=True)
    options = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="naim-mcp-stdio-") as work:
        with control_node(options.cli, work) as controller:
            _, secret = issue_key(controller, "admin", planes="read")
            program = Program(options.cli, f"http://127.0.0.1:{controller.port}", work)
            check_requests(program, secret)
            check_keys(program, secret, work)
            check_deep_message(program, secret)
            check_silent_controller(options.cli, secret, work)
            check_stopped_controller(options.cli, secret, work)


if __name__ == "__main__":
    main()
