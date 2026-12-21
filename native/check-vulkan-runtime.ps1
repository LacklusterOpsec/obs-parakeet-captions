<#
.SYNOPSIS
    Verify that a built Vulkan runtime variant is complete and not mixed with CUDA.

.DESCRIPTION
    Checks native/runtime/build/<variant>/bin (default variant: vulkan) for
    parakeet.dll and pkc_ggml-vulkan.dll, ensures no CUDA runtime/backend DLLs
    were staged into the variant, and warns if the system Vulkan loader
    (vulkan-1.dll) is missing. The loader is provided by GPU drivers, not
    bundled in the release package.

.EXAMPLE
    pwsh -File native/check-vulkan-runtime.ps1
    pwsh -File native/check-vulkan-runtime.ps1 -Variant vulkan -BinDir C:\temp\vulkan\bin
#>
[CmdletBinding()]
param(
    [string]$Variant = "vulkan",
    [string]$BinDir = ""
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
if (-not $BinDir) {
    $BinDir = Join-Path $root "native\runtime\build\$Variant\bin"
}
if (-not (Test-Path $BinDir)) {
    throw "Vulkan runtime directory not found: $BinDir"
}

$required = @("parakeet.dll", "pkc_ggml-vulkan.dll")
foreach ($name in $required) {
    if (-not (Test-Path (Join-Path $BinDir $name))) {
        throw "missing $name in $BinDir; build with: pwsh -File native/build-runtime.ps1 -Backend vulkan"
    }
}

$dlls = @(Get-ChildItem $BinDir -Filter '*.dll')
$cudaPresent = @($dlls | Where-Object {
    $_.Name -match '^(pkc_ggml-cuda|cublas64_|cublasLt64_|cudart64_)' -or $_.Name -match '^cublasLt64'
})
if ($cudaPresent.Count -gt 0) {
    throw "CUDA DLLs found in Vulkan runtime: $((($cudaPresent | ForEach-Object Name) -join ', '))"
}

$loader = Join-Path $env:SystemRoot "System32\vulkan-1.dll"
if (Test-Path $loader) {
    Write-Host "Vulkan loader: $loader (system-provided, not bundled)"
} else {
    Write-Warning "system Vulkan loader not found at $loader; install a Vulkan-capable GPU driver before using this runtime"
}

$manifestPath = Join-Path (Split-Path -Parent $BinDir) "runtime.json"
if (Test-Path $manifestPath) {
    $manifest = Get-Content $manifestPath -Raw | ConvertFrom-Json
    if ($manifest.backend -and $manifest.backend -ne "vulkan") {
        throw "runtime.json says backend '$($manifest.backend)', expected 'vulkan'"
    }
}

Write-Host "Vulkan runtime OK [$Variant]: $($dlls.Count) DLLs in $BinDir"
$dlls | Sort-Object Name | Select-Object Name, @{n = 'MB'; e = { [math]::Round($_.Length / 1MB, 1) } }
