<#
.SYNOPSIS
    Exercise the model downloader against the real Hugging Face repository.

.DESCRIPTION
    Four checks, all in a scratch directory (PC_MODELS_DIR), so nothing touches
    the real model folder:

      1. full download  - bytes land, digest matches
      2. resume         - a truncated .part continues instead of restarting
      3. cancel         - cancel keeps a partial file, then it resumes
      4. corruption     - a wrong digest quarantines the file as .bad

    Needs network access. Uses the real catalogue for names, sizes and digests.

.EXAMPLE
    pwsh -File native/check-download.ps1
#>
[CmdletBinding()]
param(
    [string]$Scratch = ""
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "build_x64\RelWithDebInfo\parakeet-caption-download-tests.exe"
if (-not (Test-Path $exe)) {
    throw "build the test first: cmake --build --preset windows-x64 --target parakeet-caption-download-tests"
}

if (-not $Scratch) {
    $Scratch = Join-Path $env:TEMP "pc-download-check"
}
# This script deletes its scratch directory. Refuse to point it anywhere but a
# temp folder, so it can never wipe a real models directory (or a junction to
# one).
$resolved = [System.IO.Path]::GetFullPath($Scratch)
$tempRoot = [System.IO.Path]::GetFullPath($env:TEMP)
if (-not $resolved.StartsWith($tempRoot, [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "refusing to use '$resolved': the scratch directory must be under '$tempRoot'"
}
Remove-Item $Scratch -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force -Path $Scratch | Out-Null

# Catalogue metadata for the files used here.
$tree = Join-Path $Scratch "tree.json"
& curl.exe -s --max-time 60 "https://huggingface.co/api/models/mudler/parakeet-cpp-gguf/tree/main" -o $tree
if ($LASTEXITCODE -ne 0) { throw "could not fetch the catalogue" }

$py = @'
import json,sys
want={'silero-vad-f16.gguf','realtime_eou_120m-v1-q4_k.gguf'}
for f in json.load(open(sys.argv[1],encoding='utf-8')):
    if f['path'] in want:
        print("%s|%d|%s" % (f['path'], f['size'], f['lfs']['oid']))
'@
$meta = & python -c $py $tree
if (-not $meta) { throw "catalogue did not contain the expected files" }

$small = $meta | Where-Object { $_ -like "silero-vad-f16.gguf*" }
$large = $meta | Where-Object { $_ -like "realtime_eou_120m-v1-q4_k.gguf*" }
# Python's stdout uses CRLF on Windows; strip it or the URL 404s.
$smallName, $smallSize, $smallSha = $small.Split('|') | ForEach-Object { $_.Trim() }
$largeName, $largeSize, $largeSha = $large.Split('|') | ForEach-Object { $_.Trim() }

$env:PC_MODELS_DIR = $Scratch
$script:failures = 0

function Invoke-Download([string]$name, [string]$sha, [string]$size, [int]$cancelMs = 0) {
    $callArgs = @(
        "https://huggingface.co/mudler/parakeet-cpp-gguf/resolve/main/${name}?download=true",
        $name, $sha, $size
    )
    if ($cancelMs -gt 0) { $callArgs += "$cancelMs" }
    $out = & $exe @callArgs 2>&1
    $out | Select-Object -Last 2 | ForEach-Object { Write-Host "    $_" }
    return $out
}

function Get-Digest([string]$path) {
    return (Get-FileHash -Algorithm SHA256 -Path $path).Hash.ToLower()
}

function Check([string]$label, $ok) {
    if ([bool]$ok) {
        Write-Host "PASS $label" -ForegroundColor Green
    } else {
        Write-Host "FAIL $label" -ForegroundColor Red
        $script:failures++
    }
}

Write-Host "`n== 1. full download ==" -ForegroundColor Cyan
$out = Invoke-Download $smallName $smallSha $smallSize
$dest = Join-Path $Scratch $smallName
Check "state is done" ($out -match "state=1")
Check "file exists" (Test-Path $dest)
Check "digest matches" ((Test-Path $dest) -and (Get-Digest $dest) -eq $smallSha)

Write-Host "`n== 2. resume from a truncated partial ==" -ForegroundColor Cyan
# The large file, so the transfer lasts long enough to observe the resume.
$bigDest = Join-Path $Scratch $largeName
$bigPart = "$bigDest.part"
& curl.exe -s -L -r 0-4999999 "https://huggingface.co/mudler/parakeet-cpp-gguf/resolve/main/${largeName}?download=true" -o $bigPart
$seeded = (Get-Item $bigPart).Length
Write-Host "    seeded $seeded bytes"
$out = Invoke-Download $largeName $largeSha $largeSize
Check "resumed" ($out -match "resuming at $seeded")
Check "state is done" ($out -match "state=1")
Check "digest matches after resume" ((Test-Path $bigDest) -and (Get-Digest $bigDest) -eq $largeSha)

Write-Host "`n== 3. cancel, then resume a large file ==" -ForegroundColor Cyan
Remove-Item $bigDest -Force -ErrorAction SilentlyContinue
Remove-Item $bigPart -Force -ErrorAction SilentlyContinue
$out = Invoke-Download $largeName $largeSha $largeSize 1200
Check "state is cancelled" ($out -match "state=3")
$partial = if (Test-Path $bigPart) { (Get-Item $bigPart).Length } else { 0 }
Check "partial file kept ($partial bytes)" ($partial -gt 0 -and $partial -lt [int64]$largeSize)
$out = Invoke-Download $largeName $largeSha $largeSize
Check "resumed after cancel" ($out -match "resuming at")
Check "digest matches" ((Test-Path $bigDest) -and (Get-Digest $bigDest) -eq $largeSha)

Write-Host "`n== 4. corrupted transfer is quarantined ==" -ForegroundColor Cyan
$badSha = ("0" * 64)
Remove-Item $dest -Force -ErrorAction SilentlyContinue
$out = Invoke-Download $smallName $badSha $smallSize
Check "state is failed" ($out -match "state=2")
Check "no file under the real name" (-not (Test-Path $dest))
Check "quarantined as .bad" (Test-Path "$dest.bad")

Write-Host ""
if ($failures) {
    Write-Host "$failures check(s) failed" -ForegroundColor Red
    exit 1
}
Write-Host "downloader: all checks passed" -ForegroundColor Green
