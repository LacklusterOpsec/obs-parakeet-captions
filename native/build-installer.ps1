<#
.SYNOPSIS
    Build Windows setup (EXE) installers for one or more runtime variants.

.DESCRIPTION
    Uses Inno Setup 6 (ISCC.exe) to wrap the staged packages produced by
    native/package.ps1:

      dist\obs-parakeet-captions-<variant>\obs-parakeet-captions\...

    into:

      dist\installers\obs-parakeet-captions-<version>-<variant>-setup.exe

    The installer detects the OBS installation directory from the registry,
    refuses to run while OBS is open, replaces the plugin payload at the OBS
    installation root, and never reads, moves or deletes user data under
    %APPDATA%\obs-studio\plugin_config\obs-parakeet-captions (models,
    speakers.json, saved settings).

    Run native\package.ps1 first to build the staged packages.

.EXAMPLE
    pwsh -File native/build-installer.ps1
    pwsh -File native/build-installer.ps1 -RuntimeVariant cuda13.5
    pwsh -File native/build-installer.ps1 -RuntimeVariant cuda12.9,cuda13.5,vulkan
#>
[CmdletBinding()]
param(
    [string]$Version,
    [string[]]$RuntimeVariant = @(),
    [string]$ISCC
)

$ErrorActionPreference = "Stop"
$RuntimeVariant = @($RuntimeVariant | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
$root = Split-Path -Parent $PSScriptRoot
$dist = Join-Path $root "dist"
$iss = Join-Path $PSScriptRoot "installer.iss"

if (-not $Version) {
    $specPath = Join-Path $root "buildspec.json"
    if (-not (Test-Path $specPath)) { throw "missing $specPath" }
    $Version = (Get-Content $specPath -Raw | ConvertFrom-Json).version
}
if (-not $Version) { throw "could not determine version from buildspec.json" }

if (-not $ISCC) {
    $candidates = @()
    $cmd = Get-Command iscc.exe -ErrorAction SilentlyContinue
    if ($cmd) { $candidates += $cmd.Source }
    if ($env:LOCALAPPDATA) {
        $candidates += Get-ChildItem (Join-Path $env:LOCALAPPDATA "Programs") -Directory -Filter "Inno Setup*" -ErrorAction SilentlyContinue |
            Sort-Object Name -Descending | ForEach-Object { Join-Path $_.FullName "ISCC.exe" }
    }
    if (${env:ProgramFiles(x86)}) {
        $candidates += Get-ChildItem ${env:ProgramFiles(x86)} -Directory -Filter "Inno Setup*" -ErrorAction SilentlyContinue |
            Sort-Object Name -Descending | ForEach-Object { Join-Path $_.FullName "ISCC.exe" }
    }
    if ($env:ProgramFiles) {
        $candidates += Get-ChildItem $env:ProgramFiles -Directory -Filter "Inno Setup*" -ErrorAction SilentlyContinue |
            Sort-Object Name -Descending | ForEach-Object { Join-Path $_.FullName "ISCC.exe" }
    }
    $ISCC = $candidates | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
}
if (-not $ISCC -or -not (Test-Path $ISCC)) {
    throw "Inno Setup 6 compiler (ISCC.exe) not found. Install it with 'winget install JRSoftware.InnoSetup' or pass -ISCC <path>."
}
if (-not (Test-Path $iss)) { throw "missing $iss" }

if (-not $RuntimeVariant -or $RuntimeVariant.Count -eq 0) {
    if (Test-Path $dist) {
        $RuntimeVariant = @(
            Get-ChildItem $dist -Directory -Filter "obs-parakeet-captions-*" |
                Where-Object {
                    $stage = Join-Path $_.FullName "obs-parakeet-captions"
                    Test-Path (Join-Path $stage "obs-plugins\64bit\obs-parakeet-captions.dll")
                } |
                Sort-Object Name |
                ForEach-Object { $_.Name.Substring("obs-parakeet-captions-".Length) }
        )
    }
}
if (-not $RuntimeVariant -or $RuntimeVariant.Count -eq 0) {
    throw "no staged packages under $dist; run native/package.ps1 first"
}

$outDir = Join-Path $dist "installers"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$built = @()
foreach ($variant in ($RuntimeVariant | ForEach-Object { $_.Trim() } | Where-Object { $_ })) {
    $stage = Join-Path $dist "obs-parakeet-captions-$variant\obs-parakeet-captions"
    $dll = Join-Path $stage "obs-plugins\64bit\obs-parakeet-captions.dll"
    $data = Join-Path $stage "data\obs-plugins\obs-parakeet-captions"
    if (-not (Test-Path $dll) -or -not (Test-Path $data)) {
        throw "staged package for variant '$variant' is missing under $stage; run native/package.ps1 -RuntimeVariant $variant first"
    }

    $output = Join-Path $outDir "obs-parakeet-captions-$Version-$variant-setup.exe"
    if (Test-Path $output) { Remove-Item $output -Force }

    Write-Host "Building installer [$variant] with $ISCC ..."
    & $ISCC "/Qp" "/DAppVersion=$Version" "/DVariant=$variant" $iss
    if ($LASTEXITCODE -ne 0) {
        throw "ISCC failed for variant '$variant' (exit code $LASTEXITCODE)"
    }
    if (-not (Test-Path $output)) {
        throw "ISCC reported success but $output was not produced"
    }

    $item = Get-Item $output
    $hash = (Get-FileHash $output -Algorithm SHA256).Hash
    $built += [pscustomobject]@{
        Variant = $variant
        Installer = $output
        MB = [math]::Round($item.Length / 1MB, 1)
        SHA256 = $hash
    }
    Write-Host "Installer [$variant]: $output ($($built[-1].MB) MB)"
    Write-Host "  SHA-256: $hash"
}

Write-Host ""
Write-Host "Setup executables are in $outDir"
foreach ($item in $built) {
    Write-Host "  $($item.Installer)"
}
