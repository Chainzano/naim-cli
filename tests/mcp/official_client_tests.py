#!/usr/bin/env python3
"""The official MCP client against a real controller and a real naim-cli.

Install the client first: npm ci --ignore-scripts
"""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

from mcp_access_keys import ControllerFixture, issue_key

CLIENT = Path(__file__).resolve().parent / "official_client.test.mjs"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--controller", required=True)
    parser.add_argument("--cli", required=True)
    parser.add_argument("--node", default="node")
    options = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="naim-mcp-client-") as work:
        with ControllerFixture(options.controller, work) as controller:
            manager_id, manager = issue_key(controller, "admin", planes="read", skills="manage")
            _, reader = issue_key(controller, "viewer", knowledge="read")
            setup = {"address": f"http://127.0.0.1:{controller.port}", "manager": manager,
                     "managerId": manager_id, "reader": reader,
                     "session": controller.credentials("admin")["Cookie"],
                     "cli": str(Path(options.cli).resolve())}
            return subprocess.run(
                [options.node, "--test", str(CLIENT)], timeout=180,
                env={**os.environ, "NAIM_MCP_TEST": json.dumps(setup)}).returncode


if __name__ == "__main__":
    raise SystemExit(main())
