<#
.SYNOPSIS
    Verify a built runtime's compute-device API and optionally transcribe on selected devices.

.DESCRIPTION
    Loads native/runtime/build/<Variant>/bin/parakeet.dll (or -Dll), checks the
    parakeet_capi_device_* exports, prints every device, verifies an unknown
    device name is rejected, and -- with -Model and -Wav -- selects each device
    in -Devices, transcribes the clip and checks the active-device query matches.

    The default device list for a transcription check is the first GPU reported
    by the runtime plus CPU. Passing -Devices lets you exercise a specific GPU
    (for example Vulkan0,Vulkan1,cpu). Without -Model/-Wav only enumeration and
    invalid-device validation run, so the script is safe on a machine without a
    test model.

.EXAMPLE
    pwsh -File native/check-device-runtime.ps1 -Variant vulkan

.EXAMPLE
    pwsh -File native/check-device-runtime.ps1 -Variant cuda13.5 -Model .\realtime_eou_120m-v1-q8_0.gguf -Wav .\clip.wav

.EXAMPLE
    pwsh -File native/check-device-runtime.ps1 -Variant vulkan -Model .\model.gguf -Wav .\clip.wav -Devices Vulkan0,Vulkan1,cpu
#>
[CmdletBinding()]
param(
    [string]$Variant = "cuda13.5",
    [string]$Dll = "",
    [string]$Model = "",
    [string]$Wav = "",
    [string[]]$Devices = @(),
    [switch]$RequireGpu
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot

if (-not $Dll) {
    $Dll = Join-Path $root "native\runtime\build\$Variant\bin\parakeet.dll"
}
if (-not (Test-Path $Dll)) {
    throw "runtime DLL not found: $Dll (build it with native/build-runtime.ps1, or pass -Dll)"
}
if (($Model -and -not $Wav) -or ($Wav -and -not $Model)) {
    throw "-Model and -Wav must be passed together for the transcription check"
}
if ($Model -and -not (Test-Path $Model)) { throw "model not found: $Model" }
if ($Wav -and -not (Test-Path $Wav)) { throw "WAV not found: $Wav" }

Add-Type -TypeDefinition @"
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;

public static class PkcDeviceCheck
{
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern IntPtr LoadLibraryExW(string path, IntPtr hFile, uint flags);
    [DllImport("kernel32.dll", CharSet = CharSet.Ansi, SetLastError = true)]
    private static extern IntPtr GetProcAddress(IntPtr module, string name);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate int CountFn();
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate IntPtr IndexStrFn(int index);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate IntPtr StrFn();
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate bool SetDeviceFn([MarshalAs(UnmanagedType.LPUTF8Str)] string name);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate IntPtr LoadFn([MarshalAs(UnmanagedType.LPUTF8Str)] string modelPath);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate IntPtr TranscribePathFn(IntPtr ctx, [MarshalAs(UnmanagedType.LPUTF8Str)] string wavPath, int reserved);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate IntPtr LastErrorFn(IntPtr ctx);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate void FreeStringFn(IntPtr ptr);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate void FreeFn(IntPtr ctx);

    private static IntPtr module;
    private static CountFn deviceCount;
    private static IndexStrFn deviceName;
    private static IndexStrFn deviceDescription;
    private static IndexStrFn deviceType;
    private static SetDeviceFn setDevice;
    private static StrFn deviceError;
    private static StrFn activeDevice;
    private static LoadFn loadModel;
    private static TranscribePathFn transcribePath;
    private static LastErrorFn lastError;
    private static FreeStringFn freeString;
    private static FreeFn freeCtx;

    private static IntPtr Export(string name)
    {
        IntPtr p = GetProcAddress(module, name);
        if (p == IntPtr.Zero)
            throw new InvalidOperationException("missing runtime export: " + name);
        return p;
    }

    public static void Open(string path)
    {
        // LOAD_WITH_ALTERED_SEARCH_PATH: resolve pkc_ggml*.dll from the DLL's bin directory.
        module = LoadLibraryExW(path, IntPtr.Zero, 0x00000008);
        if (module == IntPtr.Zero)
            throw new InvalidOperationException("could not load " + path + " (error " + Marshal.GetLastWin32Error() + ")");
        deviceCount = (CountFn)Marshal.GetDelegateForFunctionPointer(Export("parakeet_capi_device_count"), typeof(CountFn));
        deviceName = (IndexStrFn)Marshal.GetDelegateForFunctionPointer(Export("parakeet_capi_device_name"), typeof(IndexStrFn));
        deviceDescription = (IndexStrFn)Marshal.GetDelegateForFunctionPointer(Export("parakeet_capi_device_description"), typeof(IndexStrFn));
        deviceType = (IndexStrFn)Marshal.GetDelegateForFunctionPointer(Export("parakeet_capi_device_type"), typeof(IndexStrFn));
        setDevice = (SetDeviceFn)Marshal.GetDelegateForFunctionPointer(Export("parakeet_capi_set_device"), typeof(SetDeviceFn));
        deviceError = (StrFn)Marshal.GetDelegateForFunctionPointer(Export("parakeet_capi_device_error"), typeof(StrFn));
        activeDevice = (StrFn)Marshal.GetDelegateForFunctionPointer(Export("parakeet_capi_active_device"), typeof(StrFn));
    }

    private static string Ptr(IntPtr p)
    {
        return p == IntPtr.Zero ? "" : (Marshal.PtrToStringUTF8(p) ?? "");
    }

    // Tab-separated name/type/description; returning strings avoids PowerShell
    // coercing custom objects from Add-Type members.
    public static string[] Devices()
    {
        int count = deviceCount();
        List<string> list = new List<string>();
        for (int i = 0; i < count; ++i)
        {
            list.Add(Ptr(deviceName(i)) + "\t" + Ptr(deviceType(i)) + "\t" + Ptr(deviceDescription(i)));
        }
        return list.ToArray();
    }

    public static bool SetDevice(string name, out string error)
    {
        bool ok = setDevice(name ?? "");
        error = Ptr(deviceError());
        return ok;
    }

    public static string ActiveDevice()
    {
        return Ptr(activeDevice());
    }

    private static void ResolveTranscription()
    {
        if (loadModel != null)
            return;
        loadModel = (LoadFn)Marshal.GetDelegateForFunctionPointer(Export("parakeet_capi_load"), typeof(LoadFn));
        transcribePath = (TranscribePathFn)Marshal.GetDelegateForFunctionPointer(Export("parakeet_capi_transcribe_path"), typeof(TranscribePathFn));
        lastError = (LastErrorFn)Marshal.GetDelegateForFunctionPointer(Export("parakeet_capi_last_error"), typeof(LastErrorFn));
        freeString = (FreeStringFn)Marshal.GetDelegateForFunctionPointer(Export("parakeet_capi_free_string"), typeof(FreeStringFn));
        freeCtx = (FreeFn)Marshal.GetDelegateForFunctionPointer(Export("parakeet_capi_free"), typeof(FreeFn));
    }

    public static string Transcribe(string modelPath, string wavPath)
    {
        ResolveTranscription();
        IntPtr ctx = loadModel(modelPath);
        if (ctx == IntPtr.Zero)
            throw new InvalidOperationException("model load failed: " + Ptr(lastError(IntPtr.Zero)));
        try
        {
            IntPtr text = transcribePath(ctx, wavPath, 0);
            if (text == IntPtr.Zero)
                throw new InvalidOperationException("transcription failed: " + Ptr(lastError(ctx)));
            try
            {
                return Ptr(text);
            }
            finally
            {
                freeString(text);
            }
        }
        finally
        {
            freeCtx(ctx);
        }
    }
}
"@

[PkcDeviceCheck]::Open((Resolve-Path $Dll).Path)
$deviceList = @()
foreach ($line in [PkcDeviceCheck]::Devices()) {
    $parts = $line -split "`t", 3
    $deviceList += [pscustomobject]@{
        Name        = $parts[0]
        Type        = $parts[1]
        Description = $parts[2]
    }
}
Write-Host "Runtime: $Dll"
Write-Host "Devices: $($deviceList.Count)"
foreach ($d in $deviceList) {
    Write-Host ("  {0,-8} {1,-5} {2}" -f $d.Name, $d.Type, $d.Description)
}

if (-not ($deviceList | Where-Object { $_.Type -eq "cpu" })) {
    throw "device list has no CPU entry"
}
$gpus = @($deviceList | Where-Object { $_.Type -eq "gpu" -or $_.Type -eq "igpu" })
if ($RequireGpu -and $gpus.Count -eq 0) {
    throw "no GPU device reported by $Dll (driver missing or runtime built without its GPU backend?)"
}

$bad = "__pkc_no_such_device__"
$err = ""
if ([PkcDeviceCheck]::SetDevice($bad, [ref]$err)) {
    throw "invalid device name '$bad' was accepted"
}
if ($err -notmatch 'unknown') {
    throw "invalid device error was not descriptive: '$err'"
}
Write-Host "Invalid device rejected: $err"

if ($Model) {
    # Support both -Devices Vulkan0,Vulkan1,cpu and -File ... -Devices "Vulkan0,cpu"
    # (pwsh -File passes a comma list as one string).
    $targets = @()
    foreach ($entry in @($Devices)) {
        foreach ($part in ($entry -split ',')) {
            $name = $part.Trim()
            if ($name) { $targets += $name }
        }
    }
    if ($targets.Count -eq 0) {
        if ($gpus.Count -gt 0) { $targets = @($gpus[0].Name, "cpu") } else { $targets = @("cpu") }
    }
    foreach ($target in $targets) {
        $err = ""
        if (-not [PkcDeviceCheck]::SetDevice($target, [ref]$err)) {
            throw "could not select device '$target': $err"
        }
        $transcript = [PkcDeviceCheck]::Transcribe($Model, $Wav)
        $active = [PkcDeviceCheck]::ActiveDevice()
        if (-not $transcript.Trim()) {
            throw "empty transcript on device '$target'"
        }
        if ($active -ine $target) {
            throw "selected '$target' but runtime reports active device '$active'"
        }
        $preview = ($transcript -replace '\s+', ' ').Trim()
        if ($preview.Length -gt 90) { $preview = $preview.Substring(0, 87) + "..." }
        Write-Host ("ok device={0} active={1} transcript={2}" -f $target, $active, $preview)
    }
}

Write-Host "Device runtime OK [$Variant]: $($deviceList.Count) device(s) in $Dll"
