#!/usr/bin/env bash
# Checks that a library package is right for this computer: check-library.sh <package>.
#
# These variables also compare a value of library.json when they are not empty:
# NAIM_LIBRARY_COMMIT, NAIM_LIBRARY_BRANCH, NAIM_LIBRARY_ORIGIN, NAIM_LIBRARY_BACKEND.
set -euo pipefail

case "$(uname -m)" in
  x86_64) triplet=x64-linux ;;
  aarch64) triplet=arm64-linux ;;
  *) echo "error: there is no library for $(uname -m)" >&2; exit 1 ;;
esac
python3 - "${1:?usage: check-library.sh <package>}/library.json" "triplet=${triplet}" \
  "commit=${NAIM_LIBRARY_COMMIT:-}" "branch=${NAIM_LIBRARY_BRANCH:-}" \
  "origin=${NAIM_LIBRARY_ORIGIN:-}" "backend=${NAIM_LIBRARY_BACKEND:-}" <<'PY'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as file:
    library = json.load(file)
wrong = []
for item in sys.argv[2:]:
    name, expected = item.split("=", 1)
    if expected and library.get(name) != expected:
        wrong.append(f"error: the library has the {name} {library.get(name)!r}, not {expected!r}")
if wrong:
    sys.exit("\n".join(wrong))
PY
