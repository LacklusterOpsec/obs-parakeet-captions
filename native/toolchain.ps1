# Shared discovery helpers for the scripts under native/.
# Dot-source this file from a script: . (Join-Path $PSScriptRoot "toolchain.ps1")

function Get-ParakeetCMake {
    $cmd = Get-Command cmake.exe -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }

    $candidates = @(
        "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe",
        "C:\Program Files\CMake\bin\cmake.exe"
    )
    foreach ($candidate in $candidates) {
        if (Test-Path $candidate) { return $candidate }
    }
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
