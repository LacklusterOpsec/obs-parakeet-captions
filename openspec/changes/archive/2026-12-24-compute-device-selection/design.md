# Design

## Context

parakeet.cpp keeps one process-global backend (`pk::global_backend()`) whose
device is chosen when the first model loads, reading `PARAKEET_DEVICE`. The
pinned checkout is kept untouched and the runtime CMake project already renames
the ggml DLLs and selects CUDA vs Vulkan through `PKC_RUNTIME_BACKEND`. On a
hybrid NVIDIA + Intel machine the Vulkan variant reports `Vulkan0` (NVIDIA) and
`Vulkan1` (Intel), and CUDA reports `CUDA0` plus `CPU`. The CPU backend works
but is far too slow for live captioning.

## Goals / Non-Goals

**Goals**: let the user pick `Auto`, a specific runtime GPU, or CPU per filter
from the native pane; show the device actually loaded; apply the change without
an OBS restart when safe; make the CPU limitation unmistakable; keep all three
runtime variants and the plugin ABI layout working.

**Non-Goals**: per-worker devices in one process; changing parakeet.cpp
upstream; changing the model catalogue or download behavior; hiding CPU.

## Decisions

### C wrappers in `native/runtime/device_api.cpp`

The runtime project compiles a small `device_api.cpp` into the existing
`parakeet` target. It wraps `ggml_backend_dev_count/get/name/description/type`
for enumeration and `pk::shutdown_backend()` + `_putenv_s("PARAKEET_DEVICE", …)`
for selection, exporting `parakeet_capi_device_count`, `_name`,
`_description`, `_type`, `_error`, `_set_device` and `_active_device`.
`set_device` validates against the registry (case-insensitive, plus empty and
`cpu`) and returns 0 with a stored error for unknown names. No parakeet.cpp
files are modified; the checkout stays pinned.

### Process-global switching and deferred apply

`pc_pk_open_device` calls `parakeet_capi_set_device` only when
`allow_device_reset` is set, which the filter computes from
`pc_worker_active_count() == 0`. Workers increment/decrement a process-wide
interlocked counter around their lifetime. If another Parakeet filter is
active, the saved `device` setting is left for the next OBS start rather than
resetting a backend under a live model. Older runtimes without the device API
fall back to setting `PARAKEET_DEVICE` directly.

### Device enumeration in the properties pane

`filter_get_properties` resolves the runtime (`library_path` or bundled
`bin/parakeet.dll`), calls `pc_pk_devices`, filters to `gpu`/`igpu` entries and
builds labels `NAME — description`. `Auto (first GPU)` is first, GPUs in
runtime order next, and `CPU (slow fallback, not for live captions)` last. A
saved name the current runtime does not report is still added so the selection
is not silently lost. `pc_pk_active_device` feeds the **Active device** row and
the `device=…` log field after load.

### Refreshing warning text in place

OBS re-renders the existing properties object when a modified callback returns
true instead of calling `get_properties` again, so the device combo uses
`obs_property_set_modified_callback2` with the filter as `priv`. The callback
updates the hint and Active device descriptions/types via
`obs_property_set_description` and `obs_property_text_set_info_type`; selecting
CPU turns both rows warning-coloured and explains that CPU is not fast enough
for live captions. `%s` (not OBS's `%1` UI placeholder) is used in the C
format strings.

### Localized CPU warning

`DeviceCpu`, `DeviceHelp`, `DeviceHintCpu`, `DeviceActiveCpu` and the default
`DeviceHint` in `data/locale/en-US.ini` all state the CPU fallback is not fast
enough for live captions, and the active row shows `CPU` in warning colour when
the runtime settled on CPU.

### Refreshing the pane after the worker loads

OBS re-renders the existing properties object when a modified callback returns
true; it does not call `get_properties` again. To make the Active device and
status rows update after a device change, the worker calls an optional
`notify` callback once the model/device has finished loading (or failed).
The filter implements that callback with `obs_source_update_properties(source)`,
the OBS API designed to tell open properties views to re-query
`obs_source_properties`; OBS's filters dialog queues `ReloadProperties` on the
UI thread. The worker is joined before the filter is destroyed, so the source
pointer stays valid.

### Toolchain and build PATH

`Get-ParakeetCMake` now prefers the CMake bundled with Visual Studio Build
Tools (3.31.x) over `cmake.exe` from PATH (4.5.x), whose CUDA compiler probe
could fail to locate `cl.exe` when reconfiguring CUDA variants.
`build-runtime.ps1` writes a small build-only PATH into its child `.cmd`
(System directories, Git bash, CMake, Ninja, sh, ccache and the GPU toolkit)
because a long PowerShell-profile PATH made `vcvars64.bat` exceed cmd.exe's
8191-character variable limit with "The input line is too long".

### Committed device check script

`native/check-device-runtime.ps1` loads a variant's `parakeet.dll` with
`LoadLibraryExW` + altered search path, binds the device exports through
.NET delegates, prints devices, rejects an unknown device, and optionally
transcribes a `-Model`/`-Wav` clip on each `-Devices` entry (comma list) while
checking the active-device query matches.

## Risks / Trade-offs

- After a device change, the Active device row shows `-` until the worker
  reloads and the pane is reopened (same refresh limitation as the existing
  Status rows); the log records the actual device immediately.
- Device changes while another Parakeet filter is active wait for an OBS
  restart, because resetting the shared backend under a live model is unsafe.
- CPU remains selectable and still produces correct transcripts; the warning
  and ordering discourage using it for live captions.
- `shutdown_backend()` followed by a new load on the same runtime DLL was
  verified directly on CUDA and Vulkan; the plugin still requires the bundled
  runtime rebuilt with the device API for immediate switching.
