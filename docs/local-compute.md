# Local GPU inference

Use `naim-cli nodes compute` on a Linux host with NVIDIA Container Toolkit,
Docker and GNU timeout. This local command does not change controller
assignments. Use only devices and model files assigned to this pool.
If a controller manages the host, coordinate allocations with its operator.
Use one private state directory for all calls on a host. Do not share a
device with another pool. The lock protects callers that use that directory.

## Configuration

Prepare a local CUDA image with Node.js, NAIM inferctl and its libraries
in `/opt/rc-naim`. Its entry point must run `node /opt/rc-naim/run.cjs`.
Set `runtime` to the absolute path of [compute.cjs](../runtime/compute.cjs).
The command mounts the driver and the verified GGUF file read-only. Keep
the configuration, runtime and model directory under operator control.
Use immutable files. Replace the placeholders with local paths and hashes.

```json
{
  "image": "sha256:<64 lowercase hex characters>",
  "runtime": "/opt/naim/runtime/compute.cjs",
  "state_dir": "/var/lib/naim/local-gpu",
  "devices": [0, 3],
  "reserve_mib": 1024,
  "idle_seconds": 300,
  "max_tokens": 32,
  "models": [
    {"id":"stories260K","path":"/models/stories260K.gguf",
     "sha256":"270cba1bd5109f42d03350f60406024560464db173c0e387d91f0426d3bd256d",
     "vram_mib":1024}
  ]
}
```

Create the state directory with mode 0700. Use the same user for all
operations. Configure 1 to 16 device indices and 1 to 32 unique model IDs.
Use at most 48 ASCII letters, digits, dots, underscores or hyphens.
Start each ID with a letter or digit. Set `vram_mib` to a conservative
estimate of the cold start cost, including runtime overhead. Set the optional
`max_tokens` field to an integer from 1 to 32. The default is 32. This
limit applies to GGUF and vLLM.

## Read completion usage

Pass `--output json` to read the generated text and the completion token
count from the inference engine.

```sh
printf '%s' 'Once upon a time' | naim-cli --output json nodes compute \
  --config /etc/naim/pool.json --device 0 --action infer --model stories260K
```

The result contains `output` and `completion_tokens`. The latter is a
positive integer at most `max_tokens`. It counts generated tokens for one
request and excludes prompt tokens. Supply the driver from the same
revision as the CLI. The default CLI output is the generated text.

## Synchronize the controller library

Use a controller with [model export](https://github.com/Chainzano/naim-core/blob/b5fe6f25a3f3da153a60645e04181eeab7131b2b/docs/model-library-export.md) enabled on a dedicated local directory.
Use a read key for that controller. Save only its value in a private file
(mode 0600). Keep the key outside the container and outside the model cache.
Use HTTPS for network access. Plain HTTP is restricted to loopback.

Keep the image, runtime, state directory, devices and memory settings above.
Add the following `library` object and replace the `models` array. Use the
exact `id` of a `compute_export=true` entry in `naim-cli models list`.
Set `sha256` from a trusted copy of the file. The library ID alone cannot
verify the file contents. The local ID is the name offered for inference.

```json
{
  "library": {
    "controller": "https://controller.example",
    "access_key_file": "/etc/naim/pool.key",
    "cache_dir": "/var/lib/naim/gguf",
    "sync_seconds": 60,
    "offline_seconds": 900,
    "max_cache_bytes": 10737418240
  },
  "models": [
    {"id":"stories260K","library_id":"model-<64 lowercase hex characters>",
     "sha256":"270cba1bd5109f42d03350f60406024560464db173c0e387d91f0426d3bd256d",
     "vram_mib":1024}
  ]
}
```

Create the cache directory with mode 0700. Use the same path and quota for
all devices on one host. Use a single policy per configuration. An entry
in library mode cannot set a local model path.

```sh
naim-cli nodes compute --config /etc/naim/pool.json --device 3 --action sync
naim-cli nodes compute --config /etc/naim/pool.json --device 3 --action fetch --model stories260K
```

Both commands work without starting a GPU runtime. `sync` refreshes the
intersection of approved entries and exportable library files. It writes
a metadata snapshot. `fetch` verifies or downloads the selected file. The
result field `downloaded` is false for a verified cache hit.

Inventory refreshes metadata on demand after 1 to 3600 seconds. A new
inference request checks library membership. A cold load verifies the
shared disk file and fetches missing or corrupt files automatically.
An online request can use the resident model without reading the weights
again. Unload keeps the disk file.

When a download needs space, NAIM Core removes the least recently used
cache files eligible for cleanup. A file in use by an inference request or
mounted by a NAIM Docker container stays in the cache. A download fails
if the remaining files leave insufficient space. For a large model run
`fetch` before accepting a time-limited job. The `fetch` result includes
the count of evicted files in `evicted`.

### Controller outage

Set `offline_seconds` to the permitted age of the last successful library
snapshot in seconds. Use a value from 1 to 86400. Omit the field or set it
to 0 to disable offline admission. The snapshot is specific to the
configuration and access key. An outage never extends its lifetime.

During a connection failure or HTTP 500, 502, 503 or 504, inventory offers
approved models whose cache files have the recorded size. An offline
inference or fetch verifies the SHA-256 before use. A cache miss or
corrupt file is refused until the controller returns. Warm inference also
verifies the file during an outage.

An access denial, redirect, TLS verification failure or invalid library
response invalidates the snapshot. Withdrawal takes effect at the next
successful library check. It cannot reach an offline device until recovery
or snapshot expiry. Sync, inventory and fetch report `offline: true` when
they use offline mode. After recovery the next controller check saves a new
snapshot and restores normal downloads.

## vLLM with a storage library

Run one engine per compute catalog. The default engine `llama` uses GGUF.
For vLLM, set `engine` to `vllm`, provide a locally available CUDA image
by its full image ID and set `runtime` to the absolute path of
[compute-vllm.py](../runtime/compute-vllm.py). The image needs Python 3,
CUDA-enabled PyTorch and vLLM. Use an image that supports an unprivileged
UID. Docker runs it with the same UID and GID as the CLI. The container
has no network, uses one GPU and mounts the approved bundle read-only.
Its private executable tmpfs lets Triton load the native code it builds.

Use the same library settings. Add entries with a `library_id` for an
exportable `model-directory` and the trusted `bundle_sha256` returned by
the NAIM model bundle preparation script. Use this field in place of
`sha256`. All files in the manifest must be available, including the
configuration, tokenizer and safetensors weights. For sharded models,
include the weight index. Split different engine and image choices into
separate pools with dedicated GPUs and state directories.

```json
{
  "engine": "vllm",
  "image": "sha256:<local image ID>",
  "runtime": "/opt/naim/runtime/compute-vllm.py",
  "vllm_max_model_len": 512,
  "models": [
    {"id":"smollm","library_id":"model-<library ID>",
     "bundle_sha256":"<64 lowercase hex characters>","vram_mib":9788}
  ]
}
```

Set `vram_mib` to the vLLM memory budget for one device, including
the weights, runtime and KV cache. The CLI divides this budget by the
device memory to set vLLM GPU utilization. The fraction cannot exceed
0.98. Reserve separate space for other activity on the device.
`vllm_max_model_len` defaults to 512 and accepts 128 through 16384.
The prompt and up to 32 generated tokens must fit the context.
Model initialization may take up to 110 seconds. Use `fetch` before
offering time-limited jobs that use large bundles.

vLLM uses safetensors, eager execution, one active sequence and greedy
sampling. The driver reports `NAIM_VLLM completion_tokens=N` after a
successful CUDA readiness check and completion. Online and offline
admission use the same policy. An offline request cannot restore a
missing or failed bundle. Normal inference resumes after synchronization.

## Commands

```sh
naim-cli nodes compute --config /etc/naim/pool.json --device 3 --action inventory
printf '%s' 'Once upon a time' | naim-cli nodes compute --config /etc/naim/pool.json \
  --device 3 --action infer --model stories260K --min-vram-mib 512
naim-cli nodes compute --config /etc/naim/pool.json --device 3 --action unload
```

Inventory returns a JSON object with device identity, total and free MiB,
UTC sample time in milliseconds, eligible model IDs in `catalog` and
resident model IDs in `models`. A busy device has an empty catalog.
Poll inventory periodically to stop idle, unhealthy or over-budget
containers. There is no timer process between command calls.
Use `unload` before retiring a device or changing paths.

Inference accepts a UTF-8 prompt on stdin (up to 4096 bytes) and writes
text to stdout. Only one request runs on each device. A cold start needs
both the requested minimum and enough free memory for the model plus
the reserve. The command checks free memory again after load. The reserve
is a safety margin. Other processes can still consume VRAM. A model change
stops the old runtime. Each device can retain one model. The pilot driver
uses a 512-token context and up to 32 output tokens.
