"""Check the image of naim-cli: its program, its files, and the server in a container."""
import json
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path

IMAGE = sys.argv[1]
SERVER = sys.argv[2] if len(sys.argv) > 2 else f"naim-cli-image-test-{os.getpid()}"
VULKAN = IMAGE.endswith("-vulkan")
# The default runtime of a build host can need a GPU.
RUN = ("run", "--runtime=runc", "--network", "none")


def docker(*arguments):
    result = subprocess.run(["docker", *arguments], capture_output=True, text=True, timeout=120)
    if result.returncode != 0:
        raise AssertionError(f"docker {arguments} failed: {result.stdout}{result.stderr}")
    return result.stdout.strip()


def inside(*command):
    return docker("exec", SERVER, *command)


def healthy():
    result = subprocess.run(
        ["docker", "exec", SERVER, "curl", "-fsS", "http://127.0.0.1:18080/health"],
        capture_output=True, text=True, timeout=30)
    return result.returncode == 0 and json.loads(result.stdout)["status"] == "ok"


def wait_until_healthy():
    end = time.monotonic() + 60
    while time.monotonic() < end:
        if healthy():
            return
        running = docker("inspect", "--format", "{{.State.Running}}", SERVER)
        assert running == "true", "the server stopped"
        time.sleep(0.2)
    raise AssertionError("the server is not healthy in 60 seconds")


assert docker(*RUN, "--rm", IMAGE, "--version"), "no version"
# The restore of a control node refuses an image without this label.
label = docker("image", "inspect", "--format",
               '{{index .Config.Labels "com.naim.canonical-skills-format"}}', IMAGE)
assert label == "rocksdb-v1", f"a rollback refuses this image: {label!r}"
# Without a role the container shows the help and starts no server.
assert "serve" in docker(*RUN, "--rm", IMAGE), "no help"

# The files for the isolation of containers go to the mount of the computer. AppArmor is off in
# this folder, so the kernel of the build host gets no profile.
with tempfile.TemporaryDirectory() as folder:
    computer = Path(folder)
    enabled = computer / "sys/module/apparmor/parameters/enabled"
    enabled.parent.mkdir(parents=True)
    enabled.write_text("N\n")
    # The files get the owner of the folder, so this test can remove them.
    docker(*RUN, "--rm", "--user", f"{os.getuid()}:{os.getgid()}", "--volume", f"{computer}:/host",
           IMAGE, "node", "security", "--host-root", "/host")
    for path, mode in (("usr/lib/naim/security/runtime-network.py", 0o755),
                       ("usr/lib/naim/security/skill-runner-cgroup.py", 0o755),
                       ("etc/naim/security/naim-skill-runner.seccomp.json", 0o644),
                       ("etc/apparmor.d/naim-gpu-runtime", 0o644),
                       ("etc/apparmor.d/naim-container-runtime", 0o644),
                       ("etc/apparmor.d/naim-skill-runner", 0o644)):
        file = computer / path
        assert file.stat().st_size > 0 and file.stat().st_mode & 0o777 == mode, path

try:
    docker(*RUN, "--detach", "--name", SERVER, IMAGE, "serve",
           "--db", "/naim/state/controller.sqlite", "--artifacts-root", "/naim/artifacts",
           "--listen-host", "127.0.0.1", "--listen-port", "18080")
    wait_until_healthy()
    programs = inside("sh", "-c", "readlink /proc/[0-9]*/exe; true").splitlines()
    assert "/runtime/bin/naim-cli" in programs, programs

    inside("python3", "-c", "import zipfile; assert "
           "zipfile.ZipFile('/runtime/mcp/naim-mcp.zip').namelist()")
    inside("test", "-f", "/runtime/common/hugging_face_auth.py")
    inside("sh", "-c", 'HF_HUB_DISABLE_UPDATE_CHECK=1 "$NAIM_HF_CLI_PATH" --help')
    inside("docker", "compose", "version")
    inside("nft", "--version")
    inside("ssh", "-V")
    for program in ("losetup", "blkid", "e2fsck", "resize2fs", "mkfs.ext4", "mount", "umount",
                    "mountpoint", "ip", "nsenter", "curl", "python3", "ssh-keygen", "tar", "timeout"):
        inside("sh", "-c", f"command -v {program}")
    inside("test", "-x", "/opt/naim/huggingface/bin/python")
    contracts = json.loads(inside("cat", "/usr/share/naim/naim-contracts.json"))
    assert contracts["contract_version"] == 1 and contracts["routes"], "wrong contracts"
    inside("test", "-f", "/etc/naim/security/naim-skill-runner.seccomp.json")
    if VULKAN:
        assert "libvulkan.so.1" in inside("ldconfig", "-p"), "no Vulkan loader"
    for path in ("/usr/lib/naim/security/runtime-network.py",
                 "/usr/lib/naim/security/skill-runner-cgroup.py"):
        mode = inside("stat", "-c", "%U:%G %a", path)
        assert mode == "root:root 644", (path, mode)

    docker("stop", "-t", "30", SERVER)
    code = docker("inspect", "--format", "{{.State.ExitCode}}", SERVER)
    assert code == "0", f"the server stopped with the exit code {code}"
except BaseException:
    subprocess.run(["docker", "logs", "--tail", "100", SERVER], stdout=sys.stderr, check=False)
    raise
finally:
    subprocess.run(["docker", "rm", "--force", "--volumes", SERVER], check=False,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
print("naim_cli_image=passed")
