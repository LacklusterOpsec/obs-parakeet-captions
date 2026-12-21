# Proposal

## Why

The shipped runtime only contains the CUDA backend, so users on AMD/Intel GPUs —
or NVIDIA systems that cannot use the CUDA variants — fall back to the slow CPU
path even though parakeet.cpp supports Vulkan. A Vulkan variant gives those
machines a GPU path and is much smaller than the CUDA zips because it uses the
system Vulkan loader instead of bundling CUDA DLLs.

## What Changes

- Make the vendored runtime build backend-selectable (`PKC_RUNTIME_BACKEND`:
  `cuda` default or `vulkan`), renaming the Vulkan backend DLL to
  `pkc_ggml-vulkan.dll` alongside the existing `pkc_ggml*` names.
- Add `native/build-runtime.ps1 -Backend vulkan`, LunarG Vulkan SDK discovery
  (`VULKAN_SDK` or `C:\VulkanSDK\<version>`), and a staged `vulkan` runtime
  directory with no CUDA DLLs.
- Add `native/check-vulkan-runtime.ps1` and make `native/package.ps1` detect
  and verify CUDA vs Vulkan variants separately, rejecting mixed backends.
- Document the Vulkan variant, its system-loader requirement and packaging;
  update loader error text and third-party notices.

## Capabilities

### Modified Capabilities

- `bundled-runtime`: separate verified runtime packages for CUDA and Vulkan,
  with the Vulkan runtime using `pkc_ggml-vulkan.dll` and the system
  `vulkan-1.dll` loader.

## Out of scope

- Linux/macOS packaging (the plugin remains Windows-only).
- Bundling the Vulkan loader or GPU drivers.
- Merging CUDA and Vulkan backends into one package.
- Adding a Vulkan runner to CI or uploading a release asset as part of this change.

## Impact

- Runtime build/package scripts, toolchain discovery, loader error message,
  README/CONTRIBUTING/AGENTS/skill/notices, and OpenSpec bundled-runtime spec.
- Plugin ABI and settings are unchanged; the same plugin DLL works with any
  runtime variant in `bin\`.
- Built `obs-parakeet-captions-vulkan.zip` is ~18.7 MB (~74 MB installed) and
  was tested on NVIDIA Vulkan0 and Intel Vulkan1 plus an OBS smoke run.
