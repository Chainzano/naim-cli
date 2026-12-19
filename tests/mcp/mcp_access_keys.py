"""Access keys for the MCP tests, on the controller of the API route tests."""
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "api_routes"))

from controller_fixture import ControllerFixture  # noqa: E402,F401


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
