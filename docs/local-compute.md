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
estimate of the cold start cost, including runtime overhead.

## Synchronize the controller library

Use a controller with [model export](https://github.com/Chainzano/naim-core/blob/19f26e549c9037df7f5211451fd9991bbf1e87e1/docs/model-library-export.md) enabled on a dedicated local directory.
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
inference request always rechecks library membership. A controller outage
blocks new requests. A cold load checks the shared disk cache and fetches
missing or corrupt files automatically. A resident model can serve another
request without a disk read of the weights. Unload keeps the cache.
Withdrawal stops new admissions after synchronization. It does not erase
files or interrupt an active request. No automatic eviction frees disk
space. Keep sufficient quota or remove unused files during maintenance.
For a large model run `fetch` before accepting a time-limited job.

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
