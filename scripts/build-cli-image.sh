#!/usr/bin/env bash
# Builds the image of naim-cli: build-cli-image.sh <library> <build folder> <image tag>
#
# <library> is a folder of fetch-library.sh: it has the files of the image that are
# not the program. <build folder> is a folder of build-with-library.sh for this library.
# NAIM_IMAGE_LABEL is one more label, <key>=<value>, of the two images.
set -euo pipefail

repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
if [[ $# != 3 ]]; then
  echo "usage: build-cli-image.sh <library> <build folder> <image tag>" >&2
  exit 1
fi
library="$(cd -- "$1" && pwd)"
build_dir="$(cd -- "$2" && pwd)"
image_tag="$3"
share="${library}/share/naim"
base_recipe="${share}/runtime/base/Dockerfile"
if [[ ! -f "${base_recipe}" ]]; then
  echo "error: ${library} has no recipe of the base image. The library must have a GPU backend" >&2
  exit 1
fi
case "$(uname -m)" in
  x86_64) arch=x64 ;;
  aarch64) arch=arm64 ;;
  *) echo "error: there is no image for $(uname -m)" >&2; exit 1 ;;
esac
library_commit="$(python3 -c 'import json, sys; print(json.load(open(sys.argv[1]))["commit"])' "${library}/library.json")"

context="$(mktemp -d "${build_dir}/cli-image-context.XXXXXX")"
trap 'rm -rf -- "${context}"' EXIT
artifacts="${context}/build/linux/${arch}"
mkdir -p "${artifacts}" "${context}/contracts"
cp -R "${share}/runtime" "${share}/scripts" "${context}/"
cp "${share}/naim-contracts.json" "${context}/contracts/"
bash "${share}/scripts/stage-native-executable.sh" "${build_dir}/naim-cli" "${artifacts}/naim-cli"
bash "${share}/scripts/stage-unicode-runtime.sh" "${artifacts}/runtime-libs" "${build_dir}/naim-cli"

# The base image has its own tag, so two builds on one host do not mix.
base_tag="${image_tag}-base"
labels=()
[[ -z "${NAIM_IMAGE_LABEL:-}" ]] || labels=(--label "${NAIM_IMAGE_LABEL}")
docker build -f "${base_recipe}" "${labels[@]}" -t "${base_tag}" "${context}"
# The release writes the commit of the library into its manifest.
docker build -f "${repo_root}/Dockerfile" \
  --build-arg "BASE_IMAGE=${base_tag}" \
  --build-arg "NAIM_RUNTIME_BACKEND=$(<"${share}/naim-runtime-backend.txt")" \
  --build-arg "NAIM_ARTIFACT_OS=linux" \
  --build-arg "NAIM_ARTIFACT_ARCH=${arch}" \
  --label "com.naim.library-sha=${library_commit}" "${labels[@]}" \
  -t "${image_tag}" "${context}"
docker image rm "${base_tag}" >/dev/null
echo "image ready: ${image_tag}"
