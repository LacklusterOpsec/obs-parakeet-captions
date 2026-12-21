# Design

## Context

`native/runtime/CMakeLists.txt` always configured `project(... LANGUAGES C CXX
CUDA)`, forced `GGML_CUDA` / `PARAKEET_GGML_CUDA` on, and `build-runtime.ps1`
resolved a CUDA toolkit and copied `cublas64_*`, `cublasLt64_*`, `cudart64_*`
into `native/runtime/build/<variant>/bin`. `package.ps1` required
`pkc_ggml-cuda.dll` and ran `check-cuda-arch.ps1` for every variant.

## Goals / Non-Goals

**Goals**: one extra standalone `vulkan` runtime variant, reproducible from a
normal Vulkan SDK, staged as a complete directory with no CUDA DLLs, and safe
packaging into its own zip.

**Non-Goals**: simultaneous CUDA+Vulkan in one runtime directory, building the
Vulkan loader, changing plugin code beyond the dependency error message, or
publishing the release asset automatically.

## Decisions

### Backend selection in the runtime CMake project

`PKC_RUNTIME_BACKEND` accepts `cuda` (default) or `vulkan`. The CUDA branch
keeps the existing CUDA-language project and architecture setup; the Vulkan
branch uses `LANGUAGES C CXX`, sets `GGML_VULKAN` and `PARAKEET_GGML_VULKAN` on
and CUDA off, and adds `ggml-vulkan` to the `pkc_ggml*` output-name loop. The
plugin itself is backend-agnostic because it loads `parakeet.dll`; Windows
resolves the sibling `pkc_ggml*` DLLs from the variant's `bin\` directory.

### SDK discovery and build

`Get-ParakeetVulkanSdk` in `native/toolchain.ps1` checks an explicit root,
`VULKAN_SDK`, `C:\VulkanSDK\*`, and `glslc.exe` on PATH, requiring
`Bin\glslc.exe`, `Include\vulkan\vulkan.h` and `Lib\vulkan-1.lib`.
`build-runtime.ps1 -Backend vulkan` writes a Ninja configure command passing
`PKC_RUNTIME_BACKEND=vulkan`, explicit Vulkan include/library/glslc paths, and
stages `parakeet.dll`, `pkc_ggml-vulkan.dll`, the base/CPU/ggml DLLs and
`vcomp140.dll`; it does not copy CUDA runtime DLLs. `runtime.json` records
`backend: vulkan` plus the SDK path/version.

### Verification and packaging

`check-vulkan-runtime.ps1` requires `parakeet.dll` and `pkc_ggml-vulkan.dll`,
rejects CUDA DLLs, checks `runtime.json`, and warns if system `vulkan-1.dll` is
missing. `package.ps1` detects a variant by its backend DLL, refuses one
containing both backends or a Vulkan backend under a non-`vulkan` name, runs
the matching check, and zips each variant separately.

## Risks / Trade-offs

- Upstream parakeet.cpp marks Vulkan as supported but not CI-exercised; the
  compatibility variant is tested on NVIDIA Vulkan0 and Intel Vulkan1 here, and
  ops a Vulkan backend lacks fall back to CPU inside ggml's scheduler.
- The Vulkan loader is system-provided; a broken driver install yields a clear
  error-126 loader message and troubleshooting row.
- Vulkan shader compilation needs the LunarG SDK at build time; end users only
  need their GPU driver.
