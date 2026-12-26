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
