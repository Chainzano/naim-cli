# naim-cli

`naim-cli` is the command line program of NAIM. It is also the control node, the node agent and the MCP server. The library comes from the repository `naim-node` as the package image `naim/libnaim-dev`.

## Build

On a computer with a build folder of `naim-node`, `scripts/release/pack-library.sh` of `naim-node` makes a package folder:

```bash
scripts/build-with-library.sh <package folder>
ctest --test-dir build --output-on-failure
```

On a build host, with the pinned library:

```bash
scripts/fetch-library.sh cuda /tmp/library
scripts/build-with-library.sh /tmp/library
```

`fetch-library.sh` needs Docker, `NAIM_REGISTRY_USERNAME` and `NAIM_REGISTRY_PASSWORD_FILE`. The compiler must be the compiler of the library. The Vulkan build runs in the container of `scripts/ci/vulkan-builder.Dockerfile` (from the package).

`scripts/build-cli-image.sh <library> <build folder> <image tag>` builds the image. It needs `patchelf` and a library with a GPU backend.

The version is `0.3.<commits of this repository>`. The releases of `naim-node` had `0.2.<commits>`.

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

## Shared scripts

The scripts for SSH, the plan, the deployment lock, the update of main, the nodes, the rollback and the retention are in the package. Their source is `naim-node`; this repository has no copy. The workflows unpack them into `library/`, which Git ignores. To change a shared script, change it in `naim-node`, release the library, then move the pin.

The checks of the scripts and the workflows use no server:

```bash
NAIM_LIBRARY_DIR=<package folder> scripts/ci/check-scripts.sh
```

## The pin of the library

`library.lock.json` has the commit of `naim-node` and the digest of each image:

- `cuda`: the index `libnaim-dev:<commit>` (AMD64 and ARM64)
- `vulkan`: `libnaim-dev:<commit>-vulkan-amd64`

After a release of the library, move the pin with a pull request:

```bash
scripts/update-library.sh <full commit of naim-node>
```

`fetch-library.sh` refuses a package that does not have this commit, that is not from a release on `main`, or that has another backend or architecture.

The registry keeps only the two newest releases of the library. So the pinned images have their own tags: `retained-naim-cli` for `cuda` and `retained-naim-cli-vulkan` for `vulkan`. The gate and the release set them before a build, but only for the head of `main`: an old run does not move them back. A rollback does not change them. If a tag cannot be set, the workflow stops. A pull request does not move the tags, because `main` still uses the old pin. Merge a new pin before two more releases of the library.

### A library that is not released

`main` never accepts a package of a gate. Use it only to test a draft pull request together with a change in `naim-node`:

1. Run the gate of the pull request in `naim-node`. It makes the package `pr-<commit>`.
2. In the draft here, run `scripts/update-library.sh <full commit of naim-node> gate`.
3. Start the workflow `NAIM CLI gate` by hand on the branch of the draft, with `library_origin` = `gate`.

The gate that starts with the pull request stays red, because it accepts only a release. Do not merge a red pull request. Before the merge, release the library and run `scripts/update-library.sh <full commit>` without `gate`. The gate on `main` and the release stop with an error when the pin is not a release, also with the workflow input.

## Workflows

`NAIM CLI gate` runs for each pull request and for each change on `main`. It checks the scripts, then builds and tests the program and its AMD64 image on buildhost. It pushes no image.

`NAIM CLI release` starts by hand, in each mode only from the branch `main`:

| `release_mode` | Result |
|---|---|
| `build-and-deploy` | Builds the images that are not published yet, then updates main and the nodes |
| `build-only` | Publishes the images `naim-cli:<commit>` and `<commit>-vulkan-amd64` |
| `deploy-only` | Deploys published images. `revision` selects another commit |
| `rollback` | Puts main back to the state before the release `revision` |

A rollback puts the database and the Skills store of the snapshot back. Changes after the snapshot are lost.

A rollback does not need buildhost or the registry to get its scripts. Each deployment saves the shared scripts on main before it changes main, in `/srv/example/control/releases/library-scripts/<commit of the library>/`. The file `current-naim-cli` in `library-scripts` has the commit of the last deployment of this repository. Main keeps the three newest folders and the folders of all `current-*` files. Only when main has no copy, the rollback gets the scripts from the pinned package on buildhost.

Only one deployment at a time changes main: all repositories use the same lock on main. A release that fails between two states keeps the lock, and its error shows the owner of the lock. Give this owner as `lock_owner` when you start the rollback. The owner is the text `<repository>/<run>`.
