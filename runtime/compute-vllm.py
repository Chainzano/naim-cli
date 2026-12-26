"""Run one local vLLM model with the NAIM compute driver protocol."""

import argparse
import json
import os
from pathlib import Path
import re
import signal
import subprocess
import sys
import time
from urllib.error import URLError
from urllib.request import Request, urlopen


MODEL_ROOT = Path("/opt/naim-model")
PROOF = Path("/tmp/naim-vllm-ready.json")
ADDRESS = "http://127.0.0.1:18081"
MAX_REPLY = 1024 * 1024


def model_id():
    value = os.environ.get("NAIM_MODEL_ID", "")
    if not re.fullmatch(r"[a-zA-Z0-9][a-zA-Z0-9_.-]{0,47}", value):
        raise ValueError("Invalid NAIM model ID.")
    return value


def request(path, payload=None, timeout=1):
    req = Request(ADDRESS + path, data=json.dumps(payload).encode() if payload else None,
                  headers={"Content-Type": "application/json"})
    with urlopen(req, timeout=timeout) as response:
        result = response.read(MAX_REPLY + 1)
    if len(result) > MAX_REPLY:
        raise RuntimeError("The vLLM response exceeds the limit.")
    return result


def gpu_proof():
    check = """
import torch
from vllm.platforms import current_platform
if not (current_platform.is_cuda() and torch.version.cuda and torch.cuda.is_available()
        and torch.cuda.device_count() == 1):
    raise SystemExit("The vLLM driver requires one visible CUDA device.")
print(torch.cuda.get_device_name(0))
"""
    device = subprocess.run([sys.executable, "-c", check], check=True, timeout=15,
                            stdout=subprocess.PIPE, text=True).stdout.strip().splitlines()
    if not device:
        raise RuntimeError("CUDA did not report a device name.")
    return {"device": device[-1]}


def serve(model):
    length = int(os.environ.get("NAIM_VLLM_MAX_MODEL_LEN", "512"))
    utilization = float(os.environ["NAIM_VLLM_MEMORY_UTILIZATION"])
    if not 128 <= length <= 16384 or not 0 < utilization <= 0.98:
        raise ValueError("Invalid vLLM resource limit.")
    if not (MODEL_ROOT / "config.json").is_file():
        raise ValueError("The vLLM model directory has no config.json.")
    proof = dict(gpu_proof(), model=model)
    environment = dict(os.environ, HF_HUB_OFFLINE="1", TRANSFORMERS_OFFLINE="1",
                       HOME="/tmp", HF_HOME="/tmp/naim-hf", XDG_CACHE_HOME="/tmp/naim-cache",
                       TRITON_CACHE_DIR="/tmp/naim-triton", PYTHONDONTWRITEBYTECODE="1")
    child = subprocess.Popen(
        [sys.executable, "-m", "vllm.entrypoints.openai.api_server",
         "--model", str(MODEL_ROOT), "--served-model-name", model,
         "--host", "127.0.0.1", "--port", "18081",
         "--load-format", "safetensors", "--max-model-len", str(length),
         "--gpu-memory-utilization", str(utilization), "--tensor-parallel-size", "1",
         "--max-num-seqs", "1", "--enforce-eager"],
        stdin=subprocess.DEVNULL, env=environment, start_new_session=True,
    )

    def stop(_signal, _frame):
        raise SystemExit(0)

    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGINT, stop)
    try:
        deadline = time.monotonic() + 105
        while child.poll() is None and time.monotonic() < deadline:
            try:
                request("/health")
            except (OSError, URLError):
                time.sleep(0.25)
                continue
            PROOF.write_text(json.dumps(proof), encoding="utf-8")
            print(f"NAIM_VLLM_RESIDENT model={model}", file=sys.stderr, flush=True)
            if child.wait() != 0:
                raise RuntimeError("vLLM exited while serving the model.")
            return
        raise RuntimeError("vLLM did not become ready.")
    finally:
        PROOF.unlink(missing_ok=True)
        for sig, timeout in [(signal.SIGTERM, 5), (signal.SIGKILL, 2)]:
            if child.poll() is not None:
                break
            try:
                os.killpg(child.pid, sig)
            except ProcessLookupError:
                break
            try:
                child.wait(timeout=timeout)
            except subprocess.TimeoutExpired:
                continue


def ready(model):
    proof = json.loads(PROOF.read_text(encoding="utf-8"))
    if proof.get("model") != model or not proof.get("device"):
        raise ValueError("No matching CUDA model is ready.")
    request("/health")


def complete(model, structured):
    raw_max_tokens = os.environ.get("NAIM_MAX_TOKENS", "32")
    if not re.fullmatch(r"[1-9]|[12][0-9]|3[0-2]", raw_max_tokens):
        raise ValueError("Invalid completion token limit.")
    max_tokens = int(raw_max_tokens)
    raw = sys.stdin.buffer.read(4097)
    prompt = raw.decode("utf-8").removesuffix("\n").removesuffix("\r")
    if len(raw) > 4096 or not prompt.strip() or "\0" in prompt:
        raise ValueError("The prompt must be nonempty and contain at most 4096 bytes.")
    result = json.loads(request("/v1/completions",
                                {"model": model, "prompt": prompt, "max_tokens": max_tokens,
                                 "temperature": 0, "seed": 1, "stream": False}, timeout=30))
    text = result["choices"][0]["text"]
    tokens = result["usage"]["completion_tokens"]
    if (result.get("model") != model or not isinstance(text, str) or not text
            or type(tokens) is not int or not 1 <= tokens <= max_tokens):
        raise ValueError("vLLM returned an invalid completion.")
    print(f"NAIM_VLLM completion_tokens={tokens}", file=sys.stderr)
    output = json.dumps(dict(output=text, completion_tokens=tokens), ensure_ascii=False) if structured else text
    sys.stdout.buffer.write(output.encode("utf-8"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    for name in ("serve", "health", "complete", "complete-json"):
        mode.add_argument("--" + name, action="store_true")
    args = parser.parse_args()
    model = model_id()
    if args.serve:
        serve(model)
    else:
        ready(model)
        if args.health:
            print(model)
        else:
            complete(model, args.complete_json)


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError, ValueError, KeyError, IndexError, subprocess.SubprocessError) as error:
        if "--health" not in sys.argv:
            print(f"Error: {error}", file=sys.stderr)
        sys.exit(1)
