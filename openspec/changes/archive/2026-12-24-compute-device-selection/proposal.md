# Proposal

## Why

On multi-GPU machines (for example an NVIDIA RTX plus an Intel iGPU running the
Vulkan runtime), parakeet.cpp chose its compute device once per process from the
first backend it saw, or from `PARAKEET_DEVICE` before launch. Users had no way
to pick a specific GPU from OBS, and the CPU fallback was only mildly labelled
as slow even though it is far too slow to be useful for live captions.

## What Changes

- Add stable C device entry points to the vendored runtime
  (`native/runtime/device_api.cpp`): enumerate devices, validate/select a
  device, report the last device error, and report the active device. Switching
  resets the process-global parakeet backend and is only allowed when no other
  Parakeet worker holds a model.
- Add `pc_pk_open_device`, `pc_pk_devices` and `pc_pk_active_device` to the
  plugin's runtime loader; track live workers in `caption-worker.c` so device
  changes apply immediately only when this filter is the sole Parakeet worker.
- Add a **Compute device** dropdown to the filter's **Model** group listing
  `Auto (first GPU)`, every GPU reported by the loaded runtime (`CUDA0`,
  `Vulkan0`, `Vulkan1`, …), and `CPU (slow fallback, not for live captions)`
  last. Persist the choice in the `device` setting and restart this filter's
  worker on change.
- Show an **Active device** row naming the device the worker actually loaded,
  and log `device=…` on the existing `worker: model loaded` line.
- Warn harder when CPU is selected or active: both the hint and the Active
  device row use warning colour and state that the CPU fallback is not fast
  enough for live captions.
- Prefer Visual Studio's bundled CMake in `native/toolchain.ps1` because newer
  CMake CUDA compiler probes broke nvcc host-tool discovery during variant
  rebuilds.
- Document the picker, CPU-fallback limitation, deferred multi-filter device
  change and troubleshooting; rebuild and package all three runtime variants.

## Capabilities

### Modified Capabilities

- `bundled-runtime`: runtime exposes device enumeration/selection/active-device
  C API; all variants carry it; CPU fallback remains available but is clearly
  non-realtime.
- `settings-panel`: new Compute device dropdown, Active device row and CPU
  warning styling/text.

## Out of scope

- Giving two Parakeet filters in the same OBS process different devices at the
  same time: the vendored runtime's backend is process-global.
- Hiding or removing the CPU fallback; it stays for troubleshooting and
  non-realtime verification.
- Making the CPU path fast enough for live captions.
- Publishing a new version or release asset as part of this change.
- Linux/macOS support.

## Impact

- `native/runtime/device_api.cpp` (new), `native/runtime/CMakeLists.txt`,
  `native/toolchain.ps1`.
- `src/parakeet-api.c/.h`, `src/caption-worker.c/.h`,
  `src/caption-filter.c`, `data/locale/en-US.ini`.
- README, CONTRIBUTING, project skill, OpenSpec specs/archive.
- Plugin/runtime builds, host checks, direct runtime device tests, OBS smoke
  tests on CUDA 13.5 (CUDA0/CPU) and Vulkan (Vulkan0/Vulkan1) and repackaged
  `dist/` zips for cuda12.9, cuda13.5 and vulkan.
