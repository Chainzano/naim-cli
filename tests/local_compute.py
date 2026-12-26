"""Exercise local compute admission without access to a GPU or Docker."""
import fcntl
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

UUID = "GPU-12345678-0000-0000-0000-123456789abc"


def check(cli, root):
    driver = root / "driver.cjs"
    driver.touch()
    weights = root / "example.gguf"
    weights.write_bytes(b"not a GGUF file")
    model = dict(id="small", path=str(weights), sha256="1" * 64, vram_mib=1024)
    cfg = dict(image="sha256:" + "2" * 64, runtime=str(driver), devices=[0],
               state_dir=str(root), reserve_mib=512, idle_seconds=60,
               models=[model, dict(model, id="large", vram_mib=8000)])
    path = root / "config.json"
    smi = root / "nvidia-smi"
    smi.write_text(f"""#!/bin/sh
case "$2" in
  --query-gpu=index,*) echo '0, 8192, 4096, 4096, 0, 40' ;;
  --query-gpu=uuid,name) echo '{UUID}, Example GPU' ;;
  *) exit 2 ;;
esac
""")
    smi.chmod(0o700)
    docker = root / "docker"
    docker.write_text('#!/bin/sh\ntouch "$MARKER"\nexit 1\n')
    docker.chmod(0o700)
    marker = root / "unexpected-docker-call"
    env = dict(os.environ, PATH=str(root) + ":" + os.environ["PATH"], MARKER=str(marker))

    def call(action, *args, refuse=None):
        path.write_text(json.dumps(cfg))
        result = subprocess.run([cli, "nodes", "compute", "--config", path, "--device", "0",
                                 "--action", action, *args], input="hello", capture_output=True,
                                text=True, timeout=8, env=env)
        if refuse:
            if not result.returncode or refuse not in result.stderr:
                raise RuntimeError(f"expected refusal {refuse}: {result.stderr}")
        else:
            result.check_returncode()
            return json.loads(result.stdout)

    report = call("inventory")
    if report["catalog"] != ["small"] or report["models"] or report["uuid"] != UUID:
        raise RuntimeError("incorrect cold model admission")
    with (root / (UUID + ".lock")).open("rb") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if call("inventory")["catalog"]:
            raise RuntimeError("busy GPU has eligible models")
        call("unload", refuse="busy")
    call("infer", "--model", "unknown", refuse="absent")
    call("infer", "--model", "large", refuse="insufficient")
    call("infer", "--model", "small", "--min-vram-mib", "5000", refuse="insufficient")
    call("infer", "--model", "small", refuse="SHA-256")
    cfg["models"].append(model)
    call("inventory", refuse="duplicate model")
    if marker.exists():
        raise RuntimeError("a refused request reached Docker")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        check(Path(sys.argv[1]).resolve(), Path(directory))
