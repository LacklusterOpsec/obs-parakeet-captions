<#
.SYNOPSIS
    Verify that a built pkc_ggml-cuda.dll contains the expected CUDA architectures.

.DESCRIPTION
    Reads the embedded cubins and PTX with cuobjdump and checks the requested
    architecture list. Real architectures require a matching cubin; virtual
    architectures require matching PTX.

    The default matches native/build-runtime.ps1:
      75-virtual,80-virtual,86-real,89-real,90-virtual,120a-real,121a-real

.EXAMPLE
    pwsh -File native/check-cuda-arch.ps1
    pwsh -File native/check-cuda-arch.ps1 -Variant cuda12.9
    pwsh -File native/check-cuda-arch.ps1 -Expected 120a -Dll path\to\pkc_ggml-cuda.dll
#>
[CmdletBinding()]
param(
    [string]$Variant = "cuda13.5",
    [string]$Dll = "",
    [string]$Expected = "",
    [string]$Cuobjdump = "",
    [string]$SummaryPath = ""
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "toolchain.ps1")

if (-not $Dll) {
    $Dll = Join-Path $PSScriptRoot "runtime\build\$Variant\bin\pkc_ggml-cuda.dll"
}
if (-not (Test-Path $Dll)) {
    throw "missing CUDA runtime DLL: $Dll"
}
if (-not $Expected) {
    if ($Variant -match '^cuda12\.9(\.|$)') {
        $Expected = "50-virtual,61-virtual,70-virtual,75-virtual,80-virtual,86-real,89-real,90-virtual,120a-real,121a-real"
    } elseif ($Variant -match '^cuda12\.') {
        $Expected = "50-virtual,61-virtual,70-virtual,75-virtual,80-virtual,86-real,89-real,90-virtual,120a-real"
    } else {
        $Expected = "75-virtual,80-virtual,86-real,89-real,90-virtual,120a-real,121a-real"
    }
}

if (-not $Cuobjdump) {
    $cmd = Get-Command cuobjdump.exe -ErrorAction SilentlyContinue
    if ($cmd) {
        $Cuobjdump = $cmd.Source
    } else {
        foreach ($root in @(Get-ParakeetCudaRoots)) {
            $candidate = Join-Path $root "bin\cuobjdump.exe"
            if (Test-Path $candidate) {
                $Cuobjdump = $candidate
                break
            }
        }
    }
}
if (-not $Cuobjdump) {
    throw "cuobjdump.exe not found (set CUDA_PATH or pass -Cuobjdump)."
}

$elfOutput = (& $Cuobjdump --list-elf $Dll 2>&1 | Out-String)
$ptxOutput = (& $Cuobjdump --list-ptx $Dll 2>&1 | Out-String)

$cubins = @([regex]::Matches($elfOutput, '(?m)\.sm_([0-9]+[a-z]?)\.cubin\b') |
    ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique)
$ptx = @([regex]::Matches($ptxOutput, '(?m)\.sm_([0-9]+[a-z]?)\.ptx\b') |
    ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique)

$wanted = @()
foreach ($raw in ($Expected -split ',')) {
    $token = $raw.Trim()
    if (-not $token) { continue }
    if ($token -eq 'native') {
        $wanted += [pscustomobject]@{ Raw = $token; Arch = 'native'; Mode = 'any' }
        continue
    }
    if ($token -notmatch '^([0-9]+[a-z]?)(?:-(real|virtual))?$') {
        throw "invalid expected architecture '$token' (use e.g. 89-real, 90-virtual or native)"
    }
    $mode = if ($Matches[2]) { $Matches[2] } else { 'any' }
    $wanted += [pscustomobject]@{ Raw = $token; Arch = $Matches[1]; Mode = $mode }
}

$missing = New-Object System.Collections.Generic.List[string]
foreach ($want in $wanted) {
    if ($want.Arch -eq 'native') {
        if ($cubins.Count -eq 0) { $missing.Add('native (no cubin found)') }
        continue
    }

    $hasCubin = $cubins -contains $want.Arch
    $hasPtx = $ptx -contains $want.Arch
    $ok = switch ($want.Mode) {
        'real' { $hasCubin }
        'virtual' { $hasPtx }
        default { $hasCubin -or $hasPtx }
    }
    if (-not $ok) {
        $missing.Add("$($want.Raw) (need $($want.Mode))")
    }
}

$cubinText = if ($cubins.Count) { $cubins -join ', ' } else { '(none)' }
$ptxText = if ($ptx.Count) { $ptx -join ', ' } else { '(none)' }
$result = if ($missing.Count) { 'FAIL' } else { 'PASS' }

Write-Host "CUDA runtime: $Dll"
Write-Host "  expected: $Expected"
Write-Host "  cubins:   $cubinText"
Write-Host "  PTX:      $ptxText"
Write-Host "  result:   $result"
if ($missing.Count) {
    Write-Host "  missing:  $($missing -join ', ')"
}

if ($SummaryPath) {
    $md = @(
        "### CUDA runtime architectures",
        "",
        "- **Artifact:** ``$Dll``",
        "- **Expected:** ``$Expected``",
        "- **Cubins:** $cubinText",
        "- **PTX:** $ptxText",
        "- **Result:** **$result**"
    )
    if ($missing.Count) {
        $md += "- **Missing:** $($missing -join ', ')"
    }
    Add-Content -Path $SummaryPath -Value ($md -join "`n")
}

if ($missing.Count) { exit 1 }
