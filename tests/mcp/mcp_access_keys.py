"""The control node of naim-cli for the MCP tests, and its access keys.

NAIM_SHARE_DIR is the folder share/naim of the library package.
"""
import json
import os
import sys

sys.path.insert(0, os.path.join(os.environ["NAIM_SHARE_DIR"], "tests"))

from controller_fixture import ControllerFixture  # noqa: E402


def control_node(program, work):
    return ControllerFixture(program, work, init_command=("db", "init"))


def issue_key(controller, owner, **permissions):
    """Returns the id and the secret of a new key. Example: skills="manage"."""
    body = {"name": "client", "model": "any", "enabled": True, "expires_at_unix": 0,
            "gpu_limit_hours": 0, "model_delete": "none",
            "permissions": {module: {"read": True, "manage": right == "manage"}
                            for module, right in permissions.items()}}
    status, _, answer = controller.request(owner, "POST", "/api/v1/mcp/keys", json.dumps(body),
                                           {"Origin": "http://naim.test"})
    if status >= 300:
        raise RuntimeError(f"no access key: {status} {answer.decode()}")
    issued = json.loads(answer)
    return issued["key"]["id"], issued["secret"]
