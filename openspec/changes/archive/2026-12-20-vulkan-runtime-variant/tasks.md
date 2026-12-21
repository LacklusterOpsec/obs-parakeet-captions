# Tasks

## 1. Runtime build support

- [x] 1.1 Add `PKC_RUNTIME_BACKEND` selection to `native/runtime/CMakeLists.txt`
  and rename the Vulkan backend target to `pkc_ggml-vulkan`
- [x] 1.2 Add `Get-ParakeetVulkanSdk` to `native/toolchain.ps1`
- [x] 1.3 Add `-Backend vulkan` to `native/build-runtime.ps1` with Vulkan
  configure flags, staging and `runtime.json` metadata

## 2. Verification and packaging

- [x] 2.1 Add `native/check-vulkan-runtime.ps1` (required DLLs, no CUDA DLLs,
  manifest, system loader warning)
- [x] 2.2 Update `native/package.ps1` to detect CUDA vs Vulkan variants, run
  the corresponding check, reject mixed backends, and package
  `obs-parakeet-captions-vulkan.zip`

## 3. Testing

- [x] 3.1 Build `native/runtime/build/vulkan` with Vulkan SDK 1.4.370.0 and
  verify `check-vulkan-runtime.ps1`
- [x] 3.2 Run attribution test harness with `PARAKEET_DEVICE=Vulkan0`
  (NVIDIA RTX 5060 Ti) and `Vulkan1` (Intel Graphics); both passed
- [x] 3.3 Install Vulkan runtime temporarily in OBS, smoke-test with
  `PARAKEET_DEVICE=Vulkan0`, then restore CUDA 13.5 runtime and scene/speakers
  backups
- [x] 3.4 Run `check-api`, `check-audio` and `openspec validate --all --strict`

## 4. Documentation and notices

- [x] 4.1 Update README, CONTRIBUTING, AGENTS, project skill, loader error
  message and `THIRD_PARTY_NOTICES.md` for the Vulkan variant
- [x] 4.2 Rebuild and package `dist/obs-parakeet-captions-vulkan.zip` (18.7 MB)
- [x] 4.3 Commit and push the Vulkan runtime variant

## Workflow follow-up

- Recorded after implementation in `openspec/changes/archive/2026-12-20-vulkan-runtime-variant/`; run `openspec validate --all --strict --archived` before completion.
