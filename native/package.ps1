<#
.SYNOPSIS
    Build one or more release zip packages for the plugin, one per runtime variant.

.DESCRIPTION
    Produces a separate directory and zip per built runtime variant (CUDA or
    Vulkan):

      dist\obs-parakeet-captions-<variant>.zip
      dist\obs-parakeet-captions-<variant>\obs-parakeet-captions\...

    Each zip contains the plugin, locale data and the complete runtime for that
    variant:

      obs-plugins\64bit\obs-parakeet-captions.dll
      data\obs-plugins\obs-parakeet-captions\locale\en-US.ini
      data\obs-plugins\obs-parakeet-captions\bin\*.dll

    With no -RuntimeVariant, every built runtime variant under native/runtime/build/
    that has a complete bin\ directory is packaged. CUDA variants are verified
    with check-cuda-arch.ps1 and the Vulkan variant with check-vulkan-runtime.ps1
    before zipping.

.EXAMPLE
    pwsh -File native/package.ps1
    pwsh -File native/package.ps1 -RuntimeVariant cuda13.5
    pwsh -File native/package.ps1 -RuntimeVariant vulkan
    pwsh -File native/package.ps1 -RuntimeVariant cuda12.9,cuda13.5,vulkan -SkipBuild
#>
[CmdletBinding()]
param(
    [string]$Configuration = "RelWithDebInfo",
    [string[]]$RuntimeVariant = @(),
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot "toolchain.ps1")

$build = Join-Path $root "build_x64\$Configuration"
$dll = Join-Path $build "obs-parakeet-captions.dll"
$locale = Join-Path $root "build_x64\rundir\$Configuration\obs-parakeet-captions\locale"
$license = Join-Path $root "LICENSE"
$notices = Join-Path $root "THIRD_PARTY_NOTICES.md"
$licensesDir = Join-Path $root "licenses"
$runtimeRoot = Join-Path $root "native\runtime\build"
$dist = Join-Path $root "dist"

if (-not $SkipBuild) {
    $cmake = Get-ParakeetCMake
    & $cmake --build --preset windows-x64
    if ($LASTEXITCODE -ne 0) { throw "build failed" }
}

if (-not (Test-Path $dll)) { throw "missing $dll" }
if (-not (Test-Path $locale)) { throw "missing $locale" }
if (-not (Test-Path $license)) { throw "missing $license" }
if (-not (Test-Path $notices)) { throw "missing $notices" }

if (-not $RuntimeVariant -or $RuntimeVariant.Count -eq 0) {
    if (Test-Path $runtimeRoot) {
        $RuntimeVariant = @(
            Get-ChildItem $runtimeRoot -Directory |
                Where-Object {
                    $bin = Join-Path $_.FullName "bin"
                    (Test-Path (Join-Path $bin "parakeet.dll")) -and
                    ((Test-Path (Join-Path $bin "pkc_ggml-cuda.dll")) -or
                     (Test-Path (Join-Path $bin "pkc_ggml-vulkan.dll")))
                } |
                Sort-Object Name |
                ForEach-Object { $_.Name }
        )
    }
}
if (-not $RuntimeVariant -or $RuntimeVariant.Count -eq 0) {
    throw "no built runtime variants under $runtimeRoot; run native/build-runtime.ps1 first"
}

New-Item -ItemType Directory -Force -Path $dist | Out-Null

$built = @()
foreach ($variant in ($RuntimeVariant | ForEach-Object { $_.Trim() } | Where-Object { $_ })) {
    $variantBuild = Join-Path $runtimeRoot $variant
    $variantBin = Join-Path $variantBuild "bin"
    $hasCuda = Test-Path (Join-Path $variantBin "pkc_ggml-cuda.dll")
    $hasVulkan = Test-Path (Join-Path $variantBin "pkc_ggml-vulkan.dll")

    if (-not (Test-Path (Join-Path $variantBin "parakeet.dll")) -or (-not $hasCuda -and -not $hasVulkan)) {
        throw "runtime variant '$variant' is not built at $variantBin; run native/build-runtime.ps1 -CudaVersion <version> (or -Backend vulkan)"
    }
    if ($hasCuda -and $hasVulkan) {
        throw "runtime variant '$variant' contains both CUDA and Vulkan backends; rebuild it cleanly"
    }
    if ($hasVulkan -and $variant -ne "vulkan") {
        throw "runtime variant '$variant' has a Vulkan backend but is not named 'vulkan'; rebuild with -Backend vulkan"
    }

    if ($hasCuda) {
        & (Join-Path $PSScriptRoot "check-cuda-arch.ps1") -Variant $variant
        if ($LASTEXITCODE -ne 0) {
            throw "CUDA architecture check failed for runtime variant '$variant'"
        }
    } else {
        & (Join-Path $PSScriptRoot "check-vulkan-runtime.ps1") -Variant $variant -BinDir $variantBin
        if ($LASTEXITCODE -ne 0) {
            throw "Vulkan runtime check failed for runtime variant '$variant'"
        }
    }

    $stage = Join-Path $dist "obs-parakeet-captions-$variant"
    if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
    $zip = Join-Path $dist "obs-parakeet-captions-$variant.zip"
    if (Test-Path $zip) { Remove-Item $zip -Force }

    $pluginDir = Join-Path $stage "obs-parakeet-captions\obs-plugins\64bit"
    $dataDir = Join-Path $stage "obs-parakeet-captions\data\obs-plugins\obs-parakeet-captions\locale"
    $runtimeDest = Join-Path $stage "obs-parakeet-captions\data\obs-plugins\obs-parakeet-captions\bin"
    $licenseDest = Join-Path $stage "obs-parakeet-captions\licenses"
    New-Item -ItemType Directory -Force -Path $pluginDir, $dataDir, $runtimeDest | Out-Null

    Copy-Item $dll $pluginDir
    Copy-Item (Join-Path $locale "en-US.ini") $dataDir
    Copy-Item (Join-Path $variantBin "*.dll") $runtimeDest
    Copy-Item $license (Join-Path $stage "obs-parakeet-captions\LICENSE")
    Copy-Item $notices (Join-Path $stage "obs-parakeet-captions\THIRD_PARTY_NOTICES.md")
    if (Test-Path $licensesDir) {
        New-Item -ItemType Directory -Force -Path $licenseDest | Out-Null
        Copy-Item (Join-Path $licensesDir "*") $licenseDest -Recurse
    }

    Compress-Archive -Path (Join-Path $stage "obs-parakeet-captions\*") -DestinationPath $zip

    $zipItem = Get-Item $zip
    $built += [pscustomobject]@{
        Variant = $variant
        Zip     = $zip
        MB      = [math]::Round($zipItem.Length / 1MB, 1)
    }
    Write-Host "Package [$variant]: $zip ($($built[-1].MB) MB)"
    Write-Host "  runtime: $variantBin"
}

Write-Host ""
Write-Host "Extract a package into the OBS install root (next to obs64.exe)."
Add-Type -AssemblyName System.IO.Compression.FileSystem
foreach ($item in $built) {
    Write-Host "  $($item.Zip)"
    $archive = [System.IO.Compression.ZipFile]::OpenRead($item.Zip)
    $archive.Entries | Where-Object { $_.FullName -match '\.dll$|en-US\.ini$|(^|/)LICENSE$|THIRD_PARTY_NOTICES\.md$|^licenses/' } |
        ForEach-Object { Write-Host "    $($_.FullName) ($([math]::Round($_.Length / 1MB, 1)) MB)" }
    $archive.Dispose()
}
