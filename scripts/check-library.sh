#!/usr/bin/env bash
# Checks the SDK commit and architecture: check-library.sh <SDK folder>.
set -euo pipefail

repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
sdk="${1:?usage: check-library.sh <SDK folder>}"

case "$(uname -m)" in
  x86_64) triplet=x64-linux ;;
  aarch64) triplet=arm64-linux ;;
  *) echo "error: there is no SDK for $(uname -m)" >&2; exit 1 ;;
esac
python3 - "${repo_root}/library.lock.json" "${sdk}/library.json" "${triplet}" <<'PY'
import json
import re
import sys
from pathlib import Path

lock_path, sdk_path = map(Path, sys.argv[1:3])
try:
    lock = json.loads(lock_path.read_text(encoding="utf-8"))
    sdk = json.loads(sdk_path.read_text(encoding="utf-8"))
except (OSError, ValueError) as error:
    sys.exit(f"error: {error}")
commit = lock.get("commit") if isinstance(lock, dict) else None
if not isinstance(commit, str) or not re.fullmatch(r"[0-9a-f]{40}", commit):
    sys.exit(f"error: {lock_path} must specify a full Git commit")
if not isinstance(sdk, dict):
    sys.exit(f"error: {sdk_path} must contain an SDK manifest")
for name, expected in (("commit", commit), ("triplet", sys.argv[3])):
    actual = sdk.get(name)
    if actual != expected:
        sys.exit(f"error: the SDK has {name} {actual!r}; expected {expected!r}")
PY
