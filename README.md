# naim-cli

`naim-cli` is the command line program of NAIM. It also runs the control node, the node agent, and the MCP server.

## Build

Build the SDK from the `naim-node` commit in the `commit` field of `library.lock.json`. Follow the build instructions in [naim-node](https://github.com/Chainzano/naim-node). From that repository, run:

```bash
cmake --build <naim-node build folder> --target naim-package
scripts/release/pack-library.sh <naim-node build folder> <new SDK folder>
```

From this repository, build and test with the SDK folder. Use the same compiler version and architecture that the SDK uses.

```bash
scripts/build-with-library.sh <SDK folder>
ctest --test-dir build --output-on-failure
```

To select a compiler, set `CXX` before you run the build script. You need CMake, Ninja, and Python 3.

To build a container image with a GPU SDK, run `scripts/build-cli-image.sh <SDK folder> <build folder> <image tag>`. You need Docker and `patchelf`.

Set `NAIM_CLI_VERSION` to set the program version. The default is `0.3.0`.

## Installation grant

The installer of a product gets its access keys with a grant. On the computer of the control node, this command makes the grant:

```bash
naim-cli access grant issue --db <database> --plan-fingerprint <SHA-256> --node-public-key <PEM file> --accounts <JSON file> --output <new file> --expires-in <300 to 3600>
```

The output file has the token of the grant, and only its owner can read the file. The command does not replace a file that exists. Without `--expires-in`, the grant is valid for 3600 seconds.

## Isolation of containers

The containers of a plane need three AppArmor profiles in the kernel of the computer, and an agent that runs as a service needs two programs and a seccomp file. `naim-cli node install` writes these files and loads the profiles. Its text tells the state in the line `node_security`. With `--skip-systemctl`, or for a user service, the profiles are not loaded. Then this command does only this work:

```bash
sudo naim-cli node security
```

An agent in a container has the programs and the seccomp file in its image, but the computer needs the profiles. Before the start of the agent, run the command with the root folder of the computer:

```bash
docker run --rm --network none --cap-add MAC_ADMIN --security-opt apparmor=unconfined \
  --volume /:/host <image of naim-cli> node security --host-root /host
```

The command uses the `apparmor_parser` of the computer. If AppArmor is off (`/sys/module/apparmor/parameters/enabled` is not `Y`), it only writes the files. Run it again after each update: it replaces the files and the profiles. `node service uninstall` keeps them, because other containers can use the profiles.

## License

NAIM is licensed under the GNU Lesser General Public License, version 3. See [LICENSE](LICENSE) and [COPYING](COPYING). Third-party components keep their own licenses.
