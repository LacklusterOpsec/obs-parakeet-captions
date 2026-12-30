<#
.SYNOPSIS
    Fetch, pin and patch the vendored parakeet.cpp source.

.DESCRIPTION
    FetchContent works on a clean build tree, but a partially-populated
    _deps/parakeet-* (or a deleted source directory with a live download stamp)
    leaves CMake trying to "update" a directory that is not a git repository.
    This script does the same job explicitly: clone the pinned commit with its
    submodules, apply the embedded-build patch, and print the cache variable to
    configure with.

.EXAMPLE
    pwsh -File native/fetch-runtime.ps1
    cmake --preset windows-x64 -DPARAKEET_SOURCE_DIR=C:/path/to/obs-parakeet-captions/.deps/parakeet-src
#>
[CmdletBinding()]
param(
    [string]$Commit = "01abde80dd018570f7590bf59fcb46a495e8c0c2",
    [string]$Destination
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot "toolchain.ps1")

if (-not $Destination) {
    $Destination = Join-Path $root ".deps\parakeet-src"
}

if (Test-Path (Join-Path $Destination ".git")) {
    Write-Host "Using existing checkout at $Destination"
    git -C $Destination fetch --quiet origin
    git -C $Destination checkout --quiet $Commit
} else {
    Remove-Item $Destination -Recurse -Force -ErrorAction SilentlyContinue
    New-Item -ItemType Directory -Force -Path (Split-Path $Destination) | Out-Null
    Write-Host "Cloning parakeet.cpp into $Destination"
    git clone --quiet https://github.com/mudler/parakeet.cpp.git $Destination
    git -C $Destination checkout --quiet $Commit
}

git -C $Destination submodule update --init --recursive --quiet

$cmake = Get-ParakeetCMake
$patch = Join-Path $PSScriptRoot "..\cmake\patches\patch-parakeet.cmake"
& $cmake "-DSRC=$($Destination -replace '\\', '/')" -P $patch
if ($LASTEXITCODE -ne 0) { throw "patching failed" }

# Local streaming latency patch: finalize the open word on EOU/EOB and expose
# the additive stream capability bit. Applied idempotently so an existing
# checkout (or a fresh checkout from fetch) gets the same runtime behavior.
$flushPatch = Join-Path $PSScriptRoot "patches\parakeet-stream-eou-flush.patch"
git -C $Destination apply --check $flushPatch *> $null
if ($LASTEXITCODE -eq 0) {
    git -C $Destination apply $flushPatch
    if ($LASTEXITCODE -ne 0) { throw "streaming EOU flush patch failed" }
} else {
    git -C $Destination apply --reverse --check $flushPatch *> $null
    if ($LASTEXITCODE -ne 0) {
        throw "streaming EOU flush patch does not apply cleanly to $Destination"
    }
    Write-Host "Streaming EOU flush patch already applied."
}

Write-Host ""
Write-Host "Pinned at $Commit, patched for embedded use."
Write-Host "Configure with:"
Write-Host "  cmake --preset windows-x64 -DPARAKEET_SOURCE_DIR=$($Destination -replace '\\', '/')"
