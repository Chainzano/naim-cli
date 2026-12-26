![Chainzano — NAIM CLI](docs/brand/cover.png)

[Wiki](https://github.com/Chainzano/naim-cli/wiki) · [NAIM Core](https://github.com/Chainzano/naim-core) · [NAIM Web UI](https://github.com/Chainzano/naim-web-ui) · [Chainzano](https://chainzano.com/products/naim) · [LGPL v3](LICENSE)

# NAIM CLI

NAIM CLI runs the control service, connects compute nodes and serves the Model Context Protocol (MCP). You can inspect the available operations before you connect to a controller.

```bash
naim-cli --version
naim-cli op list --module planes
naim-cli op describe planes.list --output json
```

See [local GPU inference](docs/local-compute.md) for controller library synchronization, verified GGUF caching and CUDA inference.

## Build

Use the core revision in [library.lock.json](library.lock.json). Build and pack the [Linux SDK](https://github.com/Chainzano/naim-core/wiki/Build-the-Linux-SDK) with the same compiler and architecture as the CLI.

If you cloned both repositories into the same directory, run the following commands from `naim-cli`.

```bash
scripts/build-with-library.sh ../naim-core/build-sdk/packed
ctest --test-dir build --output-on-failure
```

To select a compiler, set `CXX` before you run the build script. You need CMake, Ninja, and Python 3.

To build a container image with a GPU SDK, run `scripts/build-cli-image.sh <SDK folder> <build folder> <image tag>`. You need Docker and `patchelf`.

Set `NAIM_CLI_VERSION` to set the program version. The default is `0.3.0`.

### Windows x64

Open the x64 Native Tools Command Prompt for the MSVC toolset used by the Core SDK. Install CMake, Ninja, Python 3 and the OpenSSH client. Use a new build folder if you change the compiler or SDK.

```powershell
powershell -NoProfile -ExecutionPolicy RemoteSigned -File scripts/build-with-library.ps1 -Library C:/naim/core-sdk
```

Keep the DLL files next to `naim-cli.exe`. The Windows build can connect to a controller, manage training remotely and serve MCP. Linux systemd and AppArmor setup requires a Linux host.

## Register with an SSH key

A signed-in administrator can issue a one-time registration invitation.

```bash
naim-cli --output json access invites create
```

Save the token from the invitation response in a file that only you can read. Use HTTPS for remote registration. HTTP is available only on the local loopback interface.

```bash
naim-cli --controller https://naim.example register alice --ssh-key ~/.ssh/id_ed25519 < invite-token.txt
naim-cli --controller https://naim.example access me
```

The command registers the public key for the account and opens a personal CLI session. Use the private key file. You can also use its public key file if OpenSSH can sign with the corresponding loaded private key.

To recover an existing account, an administrator can use `naim-cli access users list` to find its ID, then run `naim-cli --output json access users recover <user-id>`. Use the recovery token with the same registration command and the existing username. The account keeps its role and earlier credentials.

## Installation grant

Issue a short-lived grant on the control node so an installer can obtain its access keys.

```bash
naim-cli access grant issue --db <database> --plan-fingerprint <SHA-256> --node-public-key <PEM file> --accounts <JSON file> --output <new file> --expires-in <300 to 3600>
```

The output file has the token of the grant, and only its owner can read the file. The command does not replace a file that exists. Without `--expires-in`, the grant is valid for 3600 seconds.

## Knowledge Vault registration

Use a personal administrator session to check an unused external vault registration. The check reads the controller registry without contacting the vault. Removal keeps the runtime and vault data in place.

```bash
naim-cli knowledge unregister --service-id "$service_id" --confirm false
```

To remove the registration, use its exact node name and `updated_at` value.

```bash
naim-cli knowledge unregister --service-id "$service_id" --expected-node-name "$node_name" \
  --expected-updated-at "$updated_at" --confirm true
```

## Isolation of containers

A plane uses three AppArmor profiles. The host service also needs two helper programs and a seccomp file. `naim-cli node install` writes the files and loads the profiles. Check the `node_security` output. For a user service or an installation with `--skip-systemctl`, load the profiles separately.

```bash
sudo naim-cli node security
```

The container image includes the helper programs and seccomp file. To install the profiles on the host, use a trusted image. This command grants access to the host filesystem.

```bash
docker run --rm --network none --cap-add MAC_ADMIN --security-opt apparmor=unconfined \
  --volume /:/host <image of naim-cli> node security --host-root /host
```

The command uses the `apparmor_parser` of the computer. If AppArmor is off (`/sys/module/apparmor/parameters/enabled` is not `Y`), it only writes the files. Run it again after each update: it replaces the files and the profiles. `node service uninstall` keeps them, because other containers can use the profiles.

## Training graph placement

List drafts with `naim-cli training drafts`. Read the draft with `naim-cli --output json training draft read DRAFT` and use the ID of an action from `graph.nodes`. Use `naim-cli training resources` to check node and GPU names.

```bash
naim-cli training draft place DRAFT PREPARE --node gx10
naim-cli training draft place DRAFT TRAIN --node gx10 --gpu GPU_ID \
  --peer ms-395-0 --peer-gpu /dev/dri/renderD128
```

The `--peer` option is available for paired text LoRA. It needs one selected GPU per node. Set the GPU IDs that the controller reports. Configure the LoRA profile on both workers and give both workers the same verified model and prepared dataset paths. Changing a node clears the old primary GPU selection unless the command specifies `--gpu`. Use `naim-cli training draft place DRAFT TRAIN --solo` to remove the second node. The placement edit uses the current draft revision. If another edit is saved first, read the draft again.

`naim-cli training draft read DRAFT` gives the saved revision. Use it with `naim-cli training validate DRAFT --revision REVISION` before you use `naim-cli training start DRAFT --revision REVISION`.

### Place a training group

Use `--mode joint` to request one training run that uses the selected workers. Use `--mode independent` to request a separate run on each selected GPU. Select at least two GPUs. They can be on one node or on multiple nodes.

```bash
naim-cli training draft place DRAFT TRAIN --mode joint \
  --worker gx10=GPU_ID --worker ms-395-0=/dev/dri/renderD128
naim-cli training draft place DRAFT TRAIN --mode independent \
  --worker hpc1=GPU_ID_1,GPU_ID_2
```

List each node once with all its GPU IDs. The first worker is the primary node. A group replaces any paired LoRA placement. To remove the group, use `--clear-group`. You can also use `--node` and `--gpu` with that option to select the next placement. Run `training validate` before starting. The controller checks the method, runtime and devices for the selected mode. In independent mode, the graph uses the primary worker's result. Check the other worker reports before reusing their local results.

### Recover a two-node LoRA action

Read the run with `naim-cli --output json training run snapshot RUN`. Find the training action in `run.stages`. If its `lora_checkpoint_available` is true, use its `key` as `TRAIN` in the command below.

```bash
naim-cli training recover RUN TRAIN --action resume_checkpoint
```

This starts a new attempt from the saved checkpoint with the same training settings. Both workers must be available and the run must have enough GPU time.

## License

NAIM is licensed under the GNU Lesser General Public License, version 3. See [LICENSE](LICENSE) and [COPYING](COPYING). Third-party components keep their own licenses.
