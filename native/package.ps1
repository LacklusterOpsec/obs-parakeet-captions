<#
.SYNOPSIS
    Build a release folder and zip for the plugin.

.DESCRIPTION
    Produces dist\obs-parakeet-captions\ with the layout OBS expects when the
    contents are extracted into the OBS installation:

      obs-plugins\64bit\obs-parakeet-captions.dll
      data\obs-plugins\obs-parakeet-captions\locale\en-US.ini

    and zips it to dist\obs-parakeet-captions.zip.

.EXAMPLE
    pwsh -File native/package.ps1
#>
[CmdletBinding()]
param(
    [string]$Configuration = "RelWithDebInfo",
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$build = Join-Path $root "build_x64\$Configuration"
$dll = Join-Path $build "obs-parakeet-captions.dll"
$locale = Join-Path $root "build_x64\rundir\$Configuration\obs-parakeet-captions\locale"
$runtime = Join-Path $root "build_x64\rundir\$Configuration\obs-parakeet-captions\bin"
$runtimeSource = Join-Path $root "native\runtime\build\bin"
$dist = Join-Path $root "dist"

if (-not $SkipBuild) {
    $cmake = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
    & $cmake --build --preset windows-x64
    if ($LASTEXITCODE -ne 0) { throw "build failed" }
}

if (-not (Test-Path $dll)) { throw "missing $dll" }
if (-not (Test-Path $locale)) { throw "missing $locale" }

# The plugin's post-build step copies the runtime, but a runtime rebuilt after
# the last plugin build would otherwise leave a stale pkc_ggml-cuda.dll in the
# rundir (and in the zip). Refresh it here when the runtime build tree exists.
if (Test-Path $runtimeSource) {
    New-Item -ItemType Directory -Force -Path $runtime | Out-Null
    Copy-Item (Join-Path $runtimeSource "*.dll") $runtime -Force
}

if (Test-Path $dist) { Remove-Item $dist -Recurse -Force }

$pluginDir = Join-Path $dist "obs-parakeet-captions\obs-plugins\64bit"
$dataDir = Join-Path $dist "obs-parakeet-captions\data\obs-plugins\obs-parakeet-captions\locale"
New-Item -ItemType Directory -Force -Path $pluginDir, $dataDir | Out-Null

Copy-Item $dll $pluginDir
Copy-Item (Join-Path $locale "en-US.ini") $dataDir

# Vendored parakeet runtime (parakeet.dll + pkc_ggml*.dll). Optional: a build
# without the vendored runtime still packages, just without it.
$runtimeDest = Join-Path $dist "obs-parakeet-captions\data\obs-plugins\obs-parakeet-captions\bin"
if (Test-Path $runtime) {
    New-Item -ItemType Directory -Force -Path $runtimeDest | Out-Null
    Copy-Item (Join-Path $runtime "*.dll") $runtimeDest
} else {
    Write-Warning "no vendored runtime at $runtime; package will not be self-contained"
}

$zip = Join-Path $dist "obs-parakeet-captions.zip"
Compress-Archive -Path (Join-Path $dist "obs-parakeet-captions\*") -DestinationPath $zip

Write-Host "Package: $zip"
Write-Host "Extract into the OBS install root (next to obs64.exe)."
Add-Type -AssemblyName System.IO.Compression.FileSystem
[System.IO.Compression.ZipFile]::OpenRead($zip).Entries | ForEach-Object { Write-Host "  $($_.FullName)" }
