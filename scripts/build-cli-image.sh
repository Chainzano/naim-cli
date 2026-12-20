#!/usr/bin/env bash
# Builds the image of naim-cli from a configured build folder.
set -euo pipefail

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd -- "${script_dir}/.." && pwd)"
source "${script_dir}/build-context.sh"

if [[ $# != 1 ]]; then
  echo "usage: $0 <image tag>" >&2
  exit 1
fi
image_tag="$1"

read -r target_os target_arch < <(naim_detect_host_target "${script_dir}")
build_dir="$("${script_dir}/print-build-dir.sh" "${target_os}" "${target_arch}")"
base_recipe="${build_dir}/generated/runtime/base/Dockerfile"
if [[ "${target_os}" != linux || ! -f "${base_recipe}" ]]; then
  echo "error: ${build_dir} is not a complete Linux build folder; run scripts/build-target.sh first" >&2
  exit 1
fi

# CI can set "auto". The generator then selects the number of jobs.
build_args=(--build "${build_dir}" --target naim-cli)
if [[ "${NAIM_BUILD_JOBS:-}" =~ ^[1-9][0-9]*$ ]]; then
  build_args+=(--parallel "${NAIM_BUILD_JOBS}")
fi
"$("${script_dir}/find-cmake.sh")" "${build_args[@]}"

context="$(mktemp -d "${build_dir}/cli-image-context.XXXXXX")"
trap 'rm -rf -- "${context}"' EXIT
artifacts="${context}/build/${target_os}/${target_arch}"
mkdir -p "${artifacts}" "${context}/runtime/common" "${context}/scripts/security" "${context}/contracts"
cp "${repo_root}/contracts/naim-contracts.json" "${context}/contracts/"
cp -R "${repo_root}/runtime/common/skills" "${context}/runtime/common/"
cp "${repo_root}/runtime/common/install-huggingface-client.sh" \
  "${repo_root}/runtime/common/hugging_face_auth.py" "${context}/runtime/common/"
cp "${repo_root}/scripts/naim-runtime-network.py" \
  "${repo_root}/scripts/naim-skill-runner-cgroup.py" "${context}/scripts/"
cp "${repo_root}/scripts/security/naim-skill-runner.seccomp.json" "${context}/scripts/security/"
bash "${script_dir}/stage-native-executable.sh" "${build_dir}/naim-cli" "${artifacts}/naim-cli"
bash "${script_dir}/stage-unicode-runtime.sh" "${artifacts}/runtime-libs" "${build_dir}/naim-cli"

# The base image has its own tag, so two builds on one host do not mix.
base_tag="${image_tag}-base"
docker build -f "${base_recipe}" -t "${base_tag}" "${context}"
docker build -f "${repo_root}/runtime/naim-cli/Dockerfile" \
  --build-arg "BASE_IMAGE=${base_tag}" \
  --build-arg "NAIM_RUNTIME_BACKEND=$(<"${build_dir}/naim-runtime-backend.txt")" \
  --build-arg "NAIM_ARTIFACT_OS=${target_os}" \
  --build-arg "NAIM_ARTIFACT_ARCH=${target_arch}" \
  -t "${image_tag}" "${context}"
docker image rm "${base_tag}" >/dev/null
echo "image ready: ${image_tag}"
