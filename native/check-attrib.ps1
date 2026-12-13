<#
.SYNOPSIS
    Run the VAD / diarization / speaker-attributed binding checks.

.DESCRIPTION
    Sets the PRK_LIB / PRK_BUNDLE / PRK_CLIP environment variables the test
    harness reads, then builds and runs it. Defaults point at this machine's
    parakeet-dist build and the standard bundle; override any of them.

.EXAMPLE
    pwsh -File native/check-attrib.ps1 -Clip C:\clips\two_speakers.wav

.EXAMPLE
    pwsh -File native/check-attrib.ps1 -Lib K:\other\parakeet.dll -Bundle K:\models\bundle.gguf -Clip C:\clips\a.wav
#>
[CmdletBinding()]
param(
    [string]$Lib = "C:\src\parakeet-dist\parakeet.dll",
    [string]$Bundle = "C:\Models\parakeet.bin\parakeet-bundle-standard.gguf",
    [string]$Clip = "C:\Users\user\AppData\Local\Temp\opencode\two_utt.wav",
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot

foreach ($path in @($Lib, $Bundle, $Clip)) {
    if (-not (Test-Path $path)) { throw "not found: $path" }
}

$env:PRK_LIB = $Lib
$env:PRK_BUNDLE = $Bundle
$env:PRK_CLIP = $Clip

$exe = Join-Path $root "build_x64\RelWithDebInfo\parakeet-caption-attrib-tests.exe"

if (-not $SkipBuild -or -not (Test-Path $exe)) {
    $cmake = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
    & $cmake --build --preset windows-x64 --target parakeet-caption-attrib-tests | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "build failed" }
}

& $exe
exit $LASTEXITCODE
