#!/usr/bin/env bash
# Builds naim-cli and its tests against the library only.
#
#   build-with-library.sh <library> [build folder]
#
# <library> is a folder of fetch-library.sh, or a Linux build folder of naim-node.
# From a build folder the script first makes the package in <library>/library-package.
# NAIM_CLI_VERSION gives the version, NAIM_BUILD_JOBS the number of jobs.
# check-library.sh has the variables for the expected library.
set -euo pipefail

repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
library="$(cd -- "${1:?usage: build-with-library.sh <library> [build folder]}" && pwd)"
build_dir="${2:-${repo_root}/build}"

if [[ -f "${library}/CMakeCache.txt" ]]; then
  naim_node="$(sed -n 's/^CMAKE_HOME_DIRECTORY:INTERNAL=//p' "${library}/CMakeCache.txt")"
  cmake --build "${library}" --target naim-package
  rm -rf -- "${library}/library-package"
  NAIM_LIBRARY_ORIGIN=local bash "${naim_node}/scripts/release/pack-library.sh" \
    "${library}" "${library}/library-package"
  library="${library}/library-package"
  echo "library package: ${library}"
fi
bash "${repo_root}/scripts/check-library.sh" "${library}"

library_value() {
  python3 -c 'import json, sys; print(json.load(open(sys.argv[1]))[sys.argv[2]])' \
    "${library}/library.json" "$1"
}
# The libraries are static, so the two compilers must be the same. The first word
# is the name of the program: g++ and c++ are one compiler.
compiler="${CXX:-c++}"
library_compiler="$(library_value compiler)"
compiler_version="$("${compiler}" --version | head -n1)"
if [[ "${compiler_version#* }" != "${library_compiler#* }" ]]; then
  echo "error: the library has another compiler: ${library_compiler}, not ${compiler_version}" >&2
  exit 1
fi

# CMake keeps the folder of the first library in its cache, and Ninja compares only
# times: a new package can have files that are older than the last build. So another
# library or compiler starts a new build. ("cmake --fresh" does the same, but needs CMake 3.24.)
library_id="${compiler} ${library} $(cd -- "${library}" && find . -type f -print0 | sort -z | xargs -0 sha256sum | sha256sum)"
if [[ "$(cat "${build_dir}/library-id" 2>/dev/null)" != "${library_id}" ]]; then
  rm -rf -- "${build_dir}/CMakeCache.txt" "${build_dir}/CMakeFiles"
  mkdir -p "${build_dir}"
  printf '%s\n' "${library_id}" >"${build_dir}/library-id"
fi

options=()
[[ -z "${NAIM_CLI_VERSION:-}" ]] || options+=("-DNAIM_CLI_VERSION=${NAIM_CLI_VERSION}")
cmake -S "${repo_root}" -B "${build_dir}" -G Ninja \
  -DCMAKE_BUILD_TYPE="${NAIM_BUILD_TYPE:-Release}" \
  -DCMAKE_CXX_COMPILER="${compiler}" \
  -DCMAKE_PREFIX_PATH="${library}/naim" \
  -DCMAKE_TOOLCHAIN_FILE="${library}/vcpkg/scripts/buildsystems/vcpkg.cmake" \
  -DVCPKG_INSTALLED_DIR="${library}/vcpkg/installed" \
  -DVCPKG_TARGET_TRIPLET="$(library_value triplet)" \
  -DVCPKG_MANIFEST_MODE=OFF \
  "${options[@]}"
cmake --build "${build_dir}" --parallel "${NAIM_BUILD_JOBS:-$(nproc)}"
