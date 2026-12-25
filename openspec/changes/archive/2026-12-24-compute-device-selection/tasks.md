# Tasks

## 1. Runtime device API

- [x] 1.1 Add `native/runtime/device_api.cpp` with enumeration, validation,
  selection (`shutdown_backend` + `PARAKEET_DEVICE`), error and active-device
  entry points; compile it into the `parakeet` target
- [x] 1.2 Rebuild `cuda12.9`, `cuda13.5` and `vulkan` runtimes with the device
  API; fix CMake discovery to prefer VS bundled CMake
- [x] 1.3 Verify direct transcriptions switching Vulkan runtime `Vulkan0`,
  `Vulkan1`, `cpu`; CUDA 13.5 runtime `CUDA0`, `cpu`; CUDA 12.9 runtime `CUDA0`;
  invalid device rejected

## 2. Plugin device selection

- [x] 2.1 Add `pc_pk_devices`, `pc_pk_open_device`, `pc_pk_active_device` in
  `parakeet-api.c/.h` with fallback for runtimes lacking the device API
- [x] 2.2 Add worker device/active-device plumbing, live worker count and
  deferred reset in `caption-worker.c/.h`
- [x] 2.3 Add `device` setting, dropdown, hint and Active device row in
  `caption-filter.c`; log `device=…`
- [x] 2.4 Keep CPU last, label it "not for live captions", and show warning
  hint + Active device wording when CPU is selected/active; refresh in place
  via modified callback2
- [x] 2.5 Notify the open pane via `obs_source_update_properties` when a
  worker finishes loading/fails so Active device and status update by themselves

## 3. Testing and verification

- [x] 3.1 Run `check-api` and `check-audio`; build plugin
- [x] 3.2 OBS smoke test CUDA 13.5 runtime: dropdown lists Auto, CUDA0, CPU;
  Active device CUDA0; selecting CPU restarts worker (`device=cpu`), shows
  warning hint and refreshes Active device to CPU without reopening the pane;
  selecting Auto returns to CUDA0 and refreshes automatically
- [x] 3.3 OBS smoke test Vulkan runtime: dropdown lists Auto, Vulkan0, Vulkan1
  and CPU last; selecting Vulkan1 restarts worker (`device=Vulkan1`) and Active
  device updates to Vulkan1
- [x] 3.4 Add `native/check-device-runtime.ps1`; verify enumeration, invalid
  device rejection and transcription on CUDA 13.5 `CUDA0`/`cpu` (and Vulkan
  `Vulkan0`/`Vulkan1`/`cpu` via direct test)
- [x] 3.5 Fix `build-runtime.ps1` child PATH so builds succeed with a long
  PowerShell profile; verify cuda12.9, cuda13.5 and vulkan builds/configures
- [x] 3.6 Restore CUDA 13.5 runtime, scene and speaker backups; leave OBS closed
  and installed plugin matching local build
- [x] 3.7 Run `openspec validate --all --strict --archived`

## 4. Documentation, packaging and release

- [x] 4.1 Update README, CONTRIBUTING, project skill and OpenSpec specs
- [x] 4.2 Refresh `docs/screenshots/filter-pane.png`
- [x] 4.3 Bump version to 0.3.0 and repackage
  `dist/obs-parakeet-captions-{cuda12.9,cuda13.5,vulkan}.zip`
- [x] 4.4 Commit, tag and push v0.3.0; upload assets to the GitHub release

## Workflow follow-up

- Recorded after implementation in `openspec/changes/archive/2026-12-24-compute-device-selection/`; run `openspec validate --all --strict --archived` before completion.
