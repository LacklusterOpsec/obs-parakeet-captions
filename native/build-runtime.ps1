<#
.SYNOPSIS
    Build the vendored parakeet runtime (renamed pkc_ggml*.dll).

.DESCRIPTION
    Configures and builds native/runtime as a standalone CMake project against
    the patched parakeet.cpp checkout, then reports the produced DLLs.

    CUDA builds are selected per toolkit and land in their own variant directory:
      native/runtime/build/cuda12.9/
      native/runtime/build/cuda13.5/

    The CUDA architecture list defaults to a portable set for the selected toolkit.
      12.8:  50-virtual,61-virtual,70-virtual,75-virtual,80-virtual,86-real,89-real,90-virtual,120a-real
      12.9:  same as 12.8 plus 121a-real
      13.x:  75-virtual,80-virtual,86-real,89-real,90-virtual,120a-real,121a-real
    Pass -CudaArchitectures native for a quick build for the local GPU only.

    Use -Backend vulkan to build the Vulkan backend instead; it lands in
    native/runtime/build/vulkan/ and requires the LunarG Vulkan SDK (glslc,
    headers and vulkan-1.lib; auto-detected from VULKAN_SDK or C:\VulkanSDK).

.EXAMPLE
    pwsh -File native/build-runtime.ps1
    pwsh -File native/build-runtime.ps1 -CudaVersion 13.5
    pwsh -File native/build-runtime.ps1 -CudaVersion 12.9
    pwsh -File native/build-runtime.ps1 -CudaArchitectures native -Parallel 20
    pwsh -File native/build-runtime.ps1 -Backend vulkan -Parallel 20
#>
[CmdletBinding()]
param(
    [string]$Source = "",
    [string]$Configuration = "RelWithDebInfo",
    [int]$Parallel = 20,
    [ValidateSet("cuda", "vulkan")]
    [string]$Backend = "cuda",
    [string]$CudaVersion = "",
    [string]$CudaRoot = "",
    [string]$VulkanSdk = "",
    [string]$Variant = "",
    [string]$CudaArchitectures = "",
    [switch]$Reconfigure
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot "toolchain.ps1")

$resolvedVulkanSdk = ""
$vulkanVersion = ""
$cudaVersionString = ""
$archValue = ""
$nvcc = ""

if ($Backend -eq "cuda") {
    $cudaRoots = @(Get-ParakeetCudaRoots)
    $resolvedCudaRoot = Resolve-ParakeetCudaRoot -Root $CudaRoot -Version $CudaVersion -Available $cudaRoots
    $cudaVersionString = Get-ParakeetCudaVersionString -Root $resolvedCudaRoot
    $versionMatch = [regex]::Match($cudaVersionString, '^(\d+)\.(\d+)')
    if (-not $versionMatch.Success) {
        throw "Could not determine CUDA version from '$cudaVersionString' ($resolvedCudaRoot)"
    }
    $cudaMajor = [int]$versionMatch.Groups[1].Value
    $cudaMinor = [int]$versionMatch.Groups[2].Value
    $cudaMajorMinor = "$cudaMajor.$cudaMinor"

    if (-not $Variant) { $Variant = "cuda$cudaMajorMinor" }
    if ($Variant -notmatch '^[A-Za-z0-9._-]+$') {
        throw "Invalid -Variant '$Variant' (letters, digits, dot, underscore, hyphen only)"
    }

    $archValue = ($CudaArchitectures -replace '\s', '').Trim()
    if (-not $archValue) {
        if ($cudaMajor -ge 13) {
            $archValue = "75-virtual,80-virtual,86-real,89-real,90-virtual,120a-real,121a-real"
        } elseif ($cudaMajor -eq 12 -and $cudaMinor -ge 9) {
            $archValue = "50-virtual,61-virtual,70-virtual,75-virtual,80-virtual,86-real,89-real,90-virtual,120a-real,121a-real"
        } else {
            $archValue = "50-virtual,61-virtual,70-virtual,75-virtual,80-virtual,86-real,89-real,90-virtual,120a-real"
        }
    }
    if ($archValue -ne "native" -and $archValue -notmatch '^[0-9]+[a-z]?(-real|-virtual)?(,[0-9]+[a-z]?(-real|-virtual)?)*$') {
        throw "Invalid -CudaArchitectures '$CudaArchitectures' (expected e.g. 75-virtual,86-real or native)"
    }
} else {
    $resolvedVulkanSdk = Get-ParakeetVulkanSdk -Root $VulkanSdk
    $vulkanVersion = Split-Path -Leaf $resolvedVulkanSdk
    if (-not $Variant) { $Variant = "vulkan" }
    if ($Variant -notmatch '^[A-Za-z0-9._-]+$') {
        throw "Invalid -Variant '$Variant' (letters, digits, dot, underscore, hyphen only)"
    }
}

if (-not $Source) {
    $Source = Join-Path $root ".deps\parakeet-src"
    if (-not (Test-Path (Join-Path $Source "CMakeLists.txt"))) {
        Write-Host "Source not found, fetching..."
        & (Join-Path $PSScriptRoot "fetch-runtime.ps1")
    }
}

$fwd = $Source -replace '\\', '/'
$build = Join-Path $PSScriptRoot "runtime\build\$Variant"
$runtimeDir = Join-Path $PSScriptRoot "runtime"
$cmake = Get-ParakeetCMake
$vcvars = Get-ParakeetVcVars
$vsInstall = $vcvars -replace '\\VC\\Auxiliary\\Build\\vcvars64\.bat$', ''

if ($Backend -eq "cuda") {
    $nvcc = Join-Path $resolvedCudaRoot "bin\nvcc.exe"
    if (-not (Test-Path $nvcc)) { throw "nvcc.exe not found under $resolvedCudaRoot" }
}

if ($Reconfigure -and (Test-Path $build)) {
    Remove-Item $build -Recurse -Force
}

# Ninja, not the Visual Studio generator: MSBuild's /m only parallelises across
# projects and compiles files serially inside each one (nvcc especially), so a
# 20-core machine sits at one core. Ninja runs the per-file compile rules in
# parallel.
#
# The child cmd.exe gets a small, build-only PATH. A user PowerShell profile
# can leave PATH many kilobytes long; vcvars64.bat then appends the Visual
# Studio paths and exceeds cmd.exe's 8191-character variable limit with
# "The input line is too long", before any compiler runs.
$childPath = New-Object System.Collections.Generic.List[string]
foreach ($dir in @(
    "$env:SystemRoot\System32",
    "$env:SystemRoot",
    "$env:SystemRoot\System32\wbem",
    "$env:SystemRoot\System32\WindowsPowerShell\v1.0",
    "C:\Program Files\Git\bin",
    "C:\Program Files\Git\cmd",
    (Split-Path -Parent $cmake)
)) {
    if ($dir -and (Test-Path $dir)) { $childPath.Add($dir) }
}
foreach ($tool in @("ninja.exe", "sh.exe", "ccache.exe", "sccache.exe")) {
    $cmd = Get-Command $tool -ErrorAction SilentlyContinue
    if ($cmd -and $cmd.Source) { $childPath.Add((Split-Path -Parent $cmd.Source)) }
}
$childPathText = ($childPath | Select-Object -Unique) -join ";"
if ($childPathText.Length -gt 2000) {
    throw "build PATH is unexpectedly long ($($childPathText.Length) chars): $childPathText"
}

$cmdFile = Join-Path $env:TEMP "pk-runtime-build-$Variant.cmd"
$lines = @(
    "@echo off",
    "set `"PATH=$childPathText`"",
    "call `"$vcvars`" >nul || exit /b 1"
)
if ($Backend -eq "cuda") {
    $lines += "set `"PATH=$resolvedCudaRoot\bin;%PATH%`""
    $lines += "`"$cmake`" -S `"$runtimeDir`" -B `"$build`" -G Ninja -DCMAKE_BUILD_TYPE=$Configuration -DPKC_RUNTIME_BACKEND=cuda -DPARAKEET_CUDA_ARCHITECTURES=`"$archValue`" -DCMAKE_CUDA_COMPILER=`"$nvcc`" -DPARAKEET_SOURCE_DIR=`"$fwd`" || exit /b 1"
} else {
    $lines += "set `"VULKAN_SDK=$resolvedVulkanSdk`""
    $lines += "set `"PATH=$resolvedVulkanSdk\Bin;%PATH%`""
    $lines += "`"$cmake`" -S `"$runtimeDir`" -B `"$build`" -G Ninja -DCMAKE_BUILD_TYPE=$Configuration -DPKC_RUNTIME_BACKEND=vulkan -DVulkan_GLSLC_EXECUTABLE=`"$resolvedVulkanSdk\Bin\glslc.exe`" -DVulkan_INCLUDE_DIR=`"$resolvedVulkanSdk\Include`" -DVulkan_LIBRARY=`"$resolvedVulkanSdk\Lib\vulkan-1.lib`" -DPARAKEET_SOURCE_DIR=`"$fwd`" || exit /b 1"
}
$lines += "`"$cmake`" --build `"$build`" --parallel $Parallel || exit /b 1"
Set-Content -Path $cmdFile -Value ($lines -join "`r`n") -Encoding ASCII

if ($Backend -eq "cuda") {
    Write-Host "Backend: cuda ($cudaVersionString at $resolvedCudaRoot)"
    Write-Host "Runtime variant: $Variant (architectures: $archValue)"
} else {
    Write-Host "Backend: vulkan (SDK $vulkanVersion at $resolvedVulkanSdk)"
    Write-Host "Runtime variant: $Variant"
}
& cmd.exe /c $cmdFile
if ($LASTEXITCODE -ne 0) { throw "runtime build failed" }

# Runtime dependencies that live outside the build tree: cuBLAS (CUDA toolkit)
# and the OpenMP runtime (MSVC redistributable). Without them parakeet.dll
# fails to load with error 126. DLL names carry the CUDA major version
# (cudart64_12.dll vs cudart64_13.dll).
$binDir = Join-Path $build "bin"
New-Item -ItemType Directory -Force -Path $binDir | Out-Null

if ($Backend -eq "cuda") {
    $copyRoots = @($resolvedCudaRoot) + $cudaRoots | Select-Object -Unique
    foreach ($name in "cublas64_$cudaMajor.dll", "cublasLt64_$cudaMajor.dll", "cudart64_$cudaMajor.dll") {
        if (Test-Path (Join-Path $binDir $name)) { continue }
        $found = $null
        foreach ($rootDir in $copyRoots) {
            $candidate = Join-Path $rootDir "bin\$name"
            if (Test-Path $candidate) { $found = Get-Item $candidate; break }
        }
        if (-not $found) {
            $found = Get-ChildItem -Path $copyRoots -Recurse -Filter $name -ErrorAction SilentlyContinue |
                Sort-Object FullName -Descending | Select-Object -First 1
        }
        if ($found) {
            Copy-Item $found.FullName $binDir -Force
            Write-Host "Bundled $name from $($found.DirectoryName)"
        } else {
            Write-Warning "$name not found under $($copyRoots -join ', '); the runtime will need it at load time"
        }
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
    } elseif ($Backend -eq "cuda") {
        Write-Warning "vcomp140.dll not found; the CPU backend will need it"
    }
}

# Stage parakeet.dll beside pkc_ggml*.dll so build/<variant>/bin is a complete
# self-contained runtime directory (the plugin loads parakeet.dll and Windows
# resolves pkc_ggml*.dll from the same directory). The Vulkan variant relies on
# the system Vulkan loader (vulkan-1.dll), which is installed with GPU drivers.
$parakeet = Join-Path $build "parakeet\parakeet.dll"
if (Test-Path $parakeet) {
    Copy-Item $parakeet $binDir -Force
} else {
    Write-Warning "parakeet.dll not found at $parakeet"
}

if ($Backend -eq "cuda") {
    $manifest = [ordered]@{
        variant            = $Variant
        backend            = "cuda"
        cuda_version       = $cudaVersionString
        cuda_major_minor   = $cudaMajorMinor
        cuda_root          = $resolvedCudaRoot
        cuda_architectures = $archValue
    }
} else {
    $manifest = [ordered]@{
        variant            = $Variant
        backend            = "vulkan"
        vulkan_sdk         = $resolvedVulkanSdk
        vulkan_sdk_version = $vulkanVersion
    }
}
$manifest | ConvertTo-Json | Set-Content -Path (Join-Path $build "runtime.json") -Encoding UTF8

Get-ChildItem $binDir -Filter '*.dll' |
    Sort-Object Name |
    Select-Object Name, @{n = 'MB'; e = { [math]::Round($_.Length / 1MB, 1) } }, DirectoryName
