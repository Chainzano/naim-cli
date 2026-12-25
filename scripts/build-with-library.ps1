param(
  [Parameter(Mandatory = $true)][string]$Library,
  [string]$BuildDirectory,
  [string]$Version = $env:NAIM_CLI_VERSION,
  [int]$Jobs = [Environment]::ProcessorCount
)
$ErrorActionPreference = 'Stop'
$repository = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
if (-not $BuildDirectory) {
  $BuildDirectory = Join-Path $repository 'build/windows-x64'
}
$sdk = (Resolve-Path -LiteralPath $Library).Path
$lock = Get-Content -Raw -LiteralPath (Join-Path $repository 'library.lock.json') | ConvertFrom-Json
$metadata = Get-Content -Raw -LiteralPath (Join-Path $sdk 'library.json') | ConvertFrom-Json

if ($lock.commit -notmatch '^[0-9a-f]{40}$' -or $metadata.commit -ne $lock.commit) {
  throw "Use the Core SDK for the commit in library.lock.json."
}
if ($metadata.triplet -ne 'x64-windows') {
  throw "Use the x64-windows Core SDK."
}
if ($env:VSCMD_ARG_TGT_ARCH -ne 'x64' -or -not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
  throw "Start the x64 Native Tools Command Prompt for the compiler that built the Core SDK."
}
$compiler = (Get-Item -LiteralPath (Get-Command cl.exe).Source).VersionInfo.ProductVersion
if ($metadata.compiler -ne $compiler) {
  throw "Use the MSVC toolset that built the Core SDK ($($metadata.compiler))."
}
if (-not $Version) {
  $shallow = git.exe -C $repository rev-parse --is-shallow-repository
  $count = git.exe -C $repository rev-list --count HEAD
  if ($LASTEXITCODE -ne 0 -or $shallow -ne 'false' -or $count -notmatch '^\d+$') {
    throw 'Set -Version explicitly when the full Git history is unavailable.'
  }
  $Version = "0.3.$count"
}

$options = @('-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_CXX_COMPILER=cl.exe',
  "-DCMAKE_PREFIX_PATH=$sdk/naim", "-DCMAKE_TOOLCHAIN_FILE=$sdk/vcpkg/scripts/buildsystems/vcpkg.cmake",
  "-DVCPKG_INSTALLED_DIR=$sdk/vcpkg/installed", '-DVCPKG_TARGET_TRIPLET=x64-windows',
  '-DVCPKG_MANIFEST_MODE=OFF', "-DNAIM_CLI_VERSION=$Version")
cmake.exe -S $repository -B $BuildDirectory @options
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cmake.exe --build $BuildDirectory --parallel $Jobs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
ctest.exe --test-dir $BuildDirectory --output-on-failure --no-tests=error
exit $LASTEXITCODE
