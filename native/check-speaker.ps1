<#
.SYNOPSIS
    Verify the speaker-encoder binding against a real model.

.DESCRIPTION
    Opens the encoder (the ASR bundle's `voice` component, or a standalone
    voice-detect GGUF), embeds two clips and checks that:
      - the embedding dimension and fingerprint are reported;
      - the same clip embeds identically;
      - two different voices are well apart.

    Clips may be WAV (converted with ffmpeg) or raw float32 at 16 kHz.

.EXAMPLE
    pwsh -File native/check-speaker.ps1 -Model C:\Models\parakeet.bin\parakeet-bundle-standard.gguf `
        -ClipA voices\david.wav -ClipB voices\zira.wav
#>
[CmdletBinding()]
param(
    [string]$Library = "",
    [string]$Model = "",
    [string]$ClipA = "",
    [string]$ClipB = ""
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "build_x64\RelWithDebInfo\parakeet-caption-speaker-embed-tests.exe"

if (-not (Test-Path $exe)) {
    throw "build it first: cmake --build --preset windows-x64 --target parakeet-caption-speaker-embed-tests"
}
if (-not $Model) { throw "-Model is required (a bundle with a 'voice' component, or a voice-detect GGUF)" }
if (-not $ClipA -or -not $ClipB) { throw "-ClipA and -ClipB are required (two different voices)" }

if (-not $Library) {
    $candidates = @(
        "$env:ProgramFiles\obs-studio\data\obs-plugins\obs-parakeet-captions\bin\parakeet.dll",
        (Join-Path $root "build_x64\rundir\RelWithDebInfo\obs-parakeet-captions\bin\parakeet.dll")
    )
    $Library = $candidates | Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $Library -or -not (Test-Path $Library)) { throw "-Library not found; pass the parakeet.dll path" }

$ffmpeg = (Get-Command ffmpeg -ErrorAction SilentlyContinue).Source
if (-not $ffmpeg) {
    $candidate = Join-Path $env:LOCALAPPDATA "bin\ffmpeg.exe"
    if (Test-Path $candidate) { $ffmpeg = $candidate }
}

function Convert-Clip([string]$path) {
    if ($path -like "*.f32") { return $path }
    if (-not $ffmpeg) { throw "ffmpeg not found; pass raw .f32 clips instead" }
    $out = Join-Path $env:TEMP ("pc-speaker-" + [IO.Path]::GetFileNameWithoutExtension($path) + ".f32")
    & $ffmpeg -hide_banner -loglevel error -i $path -f f32le -acodec pcm_f32le -ac 1 -ar 16000 -y $out
    if ($LASTEXITCODE -ne 0) { throw "could not convert $path" }
    return $out
}

& $exe $Library $Model (Convert-Clip $ClipA) (Convert-Clip $ClipB)
exit $LASTEXITCODE
