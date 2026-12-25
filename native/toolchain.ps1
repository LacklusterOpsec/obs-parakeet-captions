# Shared discovery helpers for the scripts under native/.
# Dot-source this file from a script: . (Join-Path $PSScriptRoot "toolchain.ps1")

function Get-ParakeetCMake {
    # Prefer Visual Studio's bundled CMake (3.31.x): the copy on PATH may be a
    # newer CMake whose CUDA compiler probe can break nvcc host-tool discovery.
    $candidates = New-Object System.Collections.Generic.List[string]
    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $paths = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null
        foreach ($path in @($paths)) {
            if (-not $path) { continue }
            $candidates.Add((Join-Path $path "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"))
        }
    }
    $candidates.Add("C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe")
    $candidates.Add("C:\Program Files\CMake\bin\cmake.exe")
    foreach ($candidate in $candidates) {
        if (Test-Path $candidate) { return $candidate }
    }

    $cmd = Get-Command cmake.exe -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    throw "cmake.exe not found on PATH or in Visual Studio Build Tools."
}

function Get-ParakeetVcVars {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $paths = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null
        foreach ($path in @($paths)) {
            if (-not $path) { continue }
            $vcvars = Join-Path $path "VC\Auxiliary\Build\vcvars64.bat"
            if (Test-Path $vcvars) { return $vcvars }
        }
    }

    $fallback = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
    if (Test-Path $fallback) { return $fallback }
    throw "vcvars64.bat not found (Visual Studio C++ build tools missing)."
}

function Get-ParakeetCudaRoots {
    $roots = New-Object System.Collections.Generic.List[string]

    if ($env:CUDA_PATH -and (Test-Path $env:CUDA_PATH)) {
        $roots.Add($env:CUDA_PATH)
    }

    $default = "C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA"
    if (Test-Path $default) {
        Get-ChildItem $default -Directory | Sort-Object Name -Descending |
            ForEach-Object { $roots.Add($_.FullName) }
    }

    $nvcc = Get-Command nvcc.exe -ErrorAction SilentlyContinue
    if ($nvcc) {
        $root = Split-Path -Parent (Split-Path -Parent $nvcc.Source)
        if ((Test-Path $root) -and (-not ($roots -contains $root))) {
            $roots.Add($root)
        }
    }

    return $roots | Select-Object -Unique
}

function Get-ParakeetCudaVersionString {
    param([string]$Root)

    $versionFile = Join-Path $Root "version.json"
    if (Test-Path $versionFile) {
        try {
            $info = Get-Content $versionFile -Raw | ConvertFrom-Json
            if ($info.cuda -and $info.cuda.version) { return [string]$info.cuda.version }
        } catch {
            # Fall back to the directory name below.
        }
    }
    $leaf = ((Split-Path -Leaf $Root) -replace '^[vV]', '')
    if ($leaf -match '^\d+\.\d+') { return $Matches[0] }
    return "unknown"
}

function Get-ParakeetVulkanSdk {
    param([string]$Root = "")

    $candidates = New-Object System.Collections.Generic.List[string]
    if ($Root) { $candidates.Add($Root) }
    if ($env:VULKAN_SDK) { $candidates.Add($env:VULKAN_SDK.Trim()) }
    $base = "C:\VulkanSDK"
    if (Test-Path $base) {
        Get-ChildItem $base -Directory | Sort-Object Name -Descending |
            ForEach-Object { $candidates.Add($_.FullName) }
    }
    $glslc = Get-Command glslc.exe -ErrorAction SilentlyContinue
    if ($glslc) {
        $candidates.Add((Split-Path -Parent (Split-Path -Parent $glslc.Source)))
    }

    foreach ($candidate in ($candidates | Where-Object { $_ } | Select-Object -Unique)) {
        if ((Test-Path (Join-Path $candidate "Bin\glslc.exe")) -and
            (Test-Path (Join-Path $candidate "Include\vulkan\vulkan.h")) -and
            (Test-Path (Join-Path $candidate "Lib\vulkan-1.lib"))) {
            return $candidate
        }
    }
    throw "Vulkan SDK not found (install the LunarG Vulkan SDK under C:\VulkanSDK or set VULKAN_SDK; glslc.exe, Include\vulkan\vulkan.h and Lib\vulkan-1.lib are required)."
}

function Resolve-ParakeetCudaRoot {
    param(
        [string]$Root = "",
        [string]$Version = "",
        [string[]]$Available = @()
    )

    if ($Root) {
        if (-not (Test-Path (Join-Path $Root "bin\nvcc.exe"))) {
            throw "nvcc.exe not found under $Root"
        }
        return $Root
    }

    $roots = @($Available | Where-Object { $_ -and (Test-Path (Join-Path $_ "bin\nvcc.exe")) })
    if (-not $roots -or $roots.Count -eq 0) {
        throw "CUDA toolkit not found (set CUDA_PATH or install under C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA)."
    }

    if ($Version) {
        $want = (($Version.Trim()) -replace '^[vV]', '')
        $parts = $want -split '\.'
        $majorMinor = if ($parts.Count -ge 2) { "$($parts[0]).$($parts[1])" } else { $want }
        foreach ($candidate in $roots) {
            $leaf = ((Split-Path -Leaf $candidate) -replace '^[vV]', '')
            if ($leaf -eq $want -or $leaf -eq $majorMinor -or $leaf -like "$majorMinor.*") {
                return $candidate
            }
        }
        $installed = ($roots | ForEach-Object { Split-Path -Leaf $_ }) -join ', '
        throw "CUDA toolkit '$Version' not found. Installed: $installed"
    }

    return $roots[0]
}
