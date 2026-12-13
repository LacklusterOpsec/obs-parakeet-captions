<#
.SYNOPSIS
    Build the vendored parakeet runtime (renamed pkc_ggml*.dll).

.DESCRIPTION
    Configures and builds native/runtime as a standalone CMake project against
    the patched parakeet.cpp checkout, then reports the produced DLLs.

.EXAMPLE
    pwsh -File native/build-runtime.ps1 -Source C:\src\parakeet.cpp
#>
[CmdletBinding()]
param(
    [string]$Source = "",
    [string]$Configuration = "RelWithDebInfo",
    [int]$Parallel = 20,
    [switch]$Reconfigure
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot

if (-not $Source) {
    $Source = Join-Path $root ".deps\parakeet-src"
    if (-not (Test-Path (Join-Path $Source "CMakeLists.txt"))) {
        Write-Host "Source not found, fetching..."
        & (Join-Path $PSScriptRoot "fetch-runtime.ps1")
    }
}

$fwd = $Source -replace '\\', '/'
$build = Join-Path $PSScriptRoot "runtime\build"
$runtimeDir = Join-Path $PSScriptRoot "runtime"
$cmake = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
$vcvars = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"

if (-not (Test-Path $vcvars)) { throw "vcvars64.bat not found at $vcvars" }

if ($Reconfigure -and (Test-Path $build)) {
    Remove-Item $build -Recurse -Force
}

# Ninja, not the Visual Studio generator: MSBuild's /m only parallelises across
# projects and compiles files serially inside each one (nvcc especially), so a
# 20-core machine sits at one core. Ninja runs the per-file compile rules in
# parallel.
$cmdFile = Join-Path $env:TEMP "pk-runtime-build.cmd"
$lines = @(
    "@echo off",
    "call `"$vcvars`" >nul || exit /b 1",
    "`"$cmake`" -S `"$runtimeDir`" -B `"$build`" -G Ninja -DCMAKE_BUILD_TYPE=$Configuration -DCMAKE_CUDA_ARCHITECTURES=native -DPARAKEET_SOURCE_DIR=`"$fwd`" || exit /b 1",
    "`"$cmake`" --build `"$build`" --parallel $Parallel || exit /b 1"
)
Set-Content -Path $cmdFile -Value ($lines -join "`r`n") -Encoding ASCII

& cmd.exe /c $cmdFile
if ($LASTEXITCODE -ne 0) { throw "runtime build failed" }

# Runtime dependencies that live outside the build tree: cuBLAS (CUDA toolkit)
# and the OpenMP runtime (MSVC redistributable). Without them parakeet.dll
# fails to load with error 126.
$binDir = Join-Path $build "bin"
New-Item -ItemType Directory -Force -Path $binDir | Out-Null

$cudaRoot = "C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA"
foreach ($name in 'cublas64_13.dll', 'cublasLt64_13.dll', 'cudart64_13.dll') {
    if (Test-Path (Join-Path $binDir $name)) { continue }
    $found = Get-ChildItem $cudaRoot -Recurse -Filter $name -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending | Select-Object -First 1
    if ($found) {
        Copy-Item $found.FullName $binDir -Force
        Write-Host "Bundled $name from $($found.DirectoryName)"
    } else {
        Write-Warning "$name not found under $cudaRoot; the runtime will need it at load time"
    }
}

if (-not (Test-Path (Join-Path $binDir 'vcomp140.dll'))) {
    $vcomp = Get-ChildItem "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Redist" `
        -Recurse -Filter 'vcomp140.dll' -ErrorAction SilentlyContinue |
        Where-Object FullName -match '\\x64\\' |
        Where-Object FullName -notmatch 'onecore' |
        Where-Object FullName -notmatch 'spectre' |
        Select-Object -First 1
    if ($vcomp) {
        Copy-Item $vcomp.FullName $binDir -Force
        Write-Host "Bundled vcomp140.dll from $($vcomp.DirectoryName)"
    } else {
        Write-Warning "vcomp140.dll not found; the CPU backend will need it"
    }
}

Get-ChildItem $build -Recurse -Filter '*.dll' |
    Where-Object { $_.Name -match '^(parakeet|pkc_ggml)' } |
    Select-Object Name, @{n = 'MB'; e = { [math]::Round($_.Length / 1MB, 1) } }, DirectoryName
