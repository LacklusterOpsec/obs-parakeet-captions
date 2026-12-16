<#
.SYNOPSIS
    Build the vendored parakeet runtime (renamed pkc_ggml*.dll).

.DESCRIPTION
    Configures and builds native/runtime as a standalone CMake project against
    the patched parakeet.cpp checkout, then reports the produced DLLs.

    By default the CUDA fatbin is built for a portable set of architectures
    (75-virtual,80-virtual,86-real,89-real,90-virtual,120a-real,121a-real).
    Pass -CudaArchitectures native for a quick build for the local GPU only.

.EXAMPLE
    pwsh -File native/build-runtime.ps1
    pwsh -File native/build-runtime.ps1 -CudaArchitectures native -Parallel 20
#>
[CmdletBinding()]
param(
    [string]$Source = "",
    [string]$Configuration = "RelWithDebInfo",
    [int]$Parallel = 20,
    [string]$CudaArchitectures = "75-virtual,80-virtual,86-real,89-real,90-virtual,120a-real,121a-real",
    [switch]$Reconfigure
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot "toolchain.ps1")

$archValue = ($CudaArchitectures -replace '\s', '').Trim()
if ($archValue -ne "native" -and $archValue -notmatch '^[0-9]+[a-z]?(-real|-virtual)?(,[0-9]+[a-z]?(-real|-virtual)?)*$') {
    throw "Invalid -CudaArchitectures '$CudaArchitectures' (expected e.g. 75-virtual,86-real or native)"
}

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
$cmake = Get-ParakeetCMake
$vcvars = Get-ParakeetVcVars
$vsInstall = $vcvars -replace '\\VC\\Auxiliary\\Build\\vcvars64\.bat$', ''
$cudaRoots = @(Get-ParakeetCudaRoots)
$cudaRoot = $cudaRoots | Select-Object -First 1
if (-not $cudaRoot) {
    throw "CUDA toolkit not found (set CUDA_PATH or install under C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA)."
}
$nvcc = Join-Path $cudaRoot "bin\nvcc.exe"
if (-not (Test-Path $nvcc)) { throw "nvcc.exe not found under $cudaRoot" }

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
    "set `"PATH=$cudaRoot\bin;%PATH%`"",
    "`"$cmake`" -S `"$runtimeDir`" -B `"$build`" -G Ninja -DCMAKE_BUILD_TYPE=$Configuration -DPARAKEET_CUDA_ARCHITECTURES=`"$archValue`" -DCMAKE_CUDA_COMPILER=`"$nvcc`" -DPARAKEET_SOURCE_DIR=`"$fwd`" || exit /b 1",
    "`"$cmake`" --build `"$build`" --parallel $Parallel || exit /b 1"
)
Set-Content -Path $cmdFile -Value ($lines -join "`r`n") -Encoding ASCII

Write-Host "CUDA architectures: $archValue (toolkit: $cudaRoot)"
& cmd.exe /c $cmdFile
if ($LASTEXITCODE -ne 0) { throw "runtime build failed" }

# Runtime dependencies that live outside the build tree: cuBLAS (CUDA toolkit)
# and the OpenMP runtime (MSVC redistributable). Without them parakeet.dll
# fails to load with error 126.
$binDir = Join-Path $build "bin"
New-Item -ItemType Directory -Force -Path $binDir | Out-Null

foreach ($name in 'cublas64_13.dll', 'cublasLt64_13.dll', 'cudart64_13.dll') {
    if (Test-Path (Join-Path $binDir $name)) { continue }
    $found = $null
    foreach ($rootDir in $cudaRoots) {
        $candidate = Join-Path $rootDir "bin\$name"
        if (Test-Path $candidate) { $found = Get-Item $candidate; break }
    }
    if (-not $found) {
        $found = Get-ChildItem -Path $cudaRoots -Recurse -Filter $name -ErrorAction SilentlyContinue |
            Sort-Object FullName -Descending | Select-Object -First 1
    }
    if ($found) {
        Copy-Item $found.FullName $binDir -Force
        Write-Host "Bundled $name from $($found.DirectoryName)"
    } else {
        Write-Warning "$name not found under $($cudaRoots -join ', '); the runtime will need it at load time"
    }
}

if (-not (Test-Path (Join-Path $binDir 'vcomp140.dll'))) {
    $redistRoots = @()
    if ($vsInstall) { $redistRoots += (Join-Path $vsInstall "VC\Redist") }
    $redistRoots += "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Redist"
    $vs2022 = "C:\Program Files (x86)\Microsoft Visual Studio\2022"
    if (Test-Path $vs2022) {
        Get-ChildItem $vs2022 -Directory -ErrorAction SilentlyContinue |
            ForEach-Object { $redistRoots += (Join-Path $_.FullName "VC\Redist") }
    }
    $redistRoots = $redistRoots | Where-Object { Test-Path $_ } | Select-Object -Unique
    $vcomp = Get-ChildItem -Path $redistRoots -Recurse -Filter 'vcomp140.dll' -ErrorAction SilentlyContinue |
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
