# Contributing to obs-parakeet-captions

Thanks for helping improve the plugin. This page covers building, testing and
submitting changes.

## Requirements

- Windows 10/11 x64
- OBS Studio 33.0.3 (the plugin is built against its ABI and Qt 6.11.1)
- Visual Studio 2022 Build Tools (MSVC x64, Windows SDK 10.0.26100)
- CMake 3.28+
- CUDA Toolkit for runtime builds:
  - **13.5.x** for the modern runtime variant (`cuda13.5`)
  - **12.9.x** for the wide-compatibility runtime variant (`cuda12.9`)
- Vulkan SDK (LunarG) for the optional Vulkan runtime variant (`vulkan`):
  needs `glslc`, Vulkan headers and `vulkan-1.lib` under `VULKAN_SDK` or
  `C:\VulkanSDK\<version>`
- Optional for testing: OBS, a GGUF model, and `cuobjdump` (ships with the CUDA
  toolkit)

## Build the plugin

```powershell
$cmake = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
& $cmake --preset windows-x64
& $cmake --build --preset windows-x64 --parallel 20
```

The plugin's post-build step copies the runtime selected by
`PKC_RUNTIME_VARIANT` (default `cuda13.5`) from
`native/runtime/build/<variant>/bin/` into
`build_x64/rundir/RelWithDebInfo/obs-parakeet-captions/bin/`. A missing runtime
is only a warning; the plugin still builds and can be run with an explicit
`library_path`.

Host tests:

```powershell
& $cmake --build build_x64 --config RelWithDebInfo --target check-api check-audio --parallel 20
```

## Build the vendored runtime

parakeet.cpp is vendored and built as its own CMake project, with its shared
libraries renamed `pkc_ggml*.dll` so they cannot collide with another OBS
plugin's `ggml.dll`.

```powershell
pwsh -File native/fetch-runtime.ps1
pwsh -File native/build-runtime.ps1 -CudaVersion 13.5 -Parallel 20   # build\cuda13.5
pwsh -File native/build-runtime.ps1 -CudaVersion 12.9 -Parallel 20   # build\cuda12.9
pwsh -File native/build-runtime.ps1 -Backend vulkan -Parallel 20     # build\vulkan
```

Each variant lands in `native/runtime/build/<variant>/bin/`. The portable
architecture lists are selected per toolkit; verify a build with:

```powershell
pwsh -File native/check-cuda-arch.ps1 -Variant cuda13.5
pwsh -File native/check-cuda-arch.ps1 -Variant cuda12.9
pwsh -File native/check-vulkan-runtime.ps1 -Variant vulkan
```

`-CudaArchitectures native` produces a quick build for the local GPU only and is
not suitable for distribution. See the CUDA compatibility section in the
README for the GPU/driver coverage of each variant.

## Package

```powershell
pwsh -File native/package.ps1
```

With no arguments this packages every built runtime variant separately and
verifies each fatbin first:

```
dist\obs-parakeet-captions-cuda12.9.zip   # wide CUDA variant
dist\obs-parakeet-captions-cuda13.5.zip   # modern CUDA variant
dist\obs-parakeet-captions-vulkan.zip     # Vulkan variant (if built)
```

Use `-RuntimeVariant cuda13.5` or `-RuntimeVariant vulkan` to package one
variant. Do not merge variants into one folder: each contains its own
`pkc_ggml*.dll` backend, and the CUDA variants depend on different CUDA runtime
major versions.

To also build per-variant Windows setup EXEs with Inno Setup 6:

```powershell
pwsh -File native/build-installer.ps1
```

The installers are written to `dist\installers\` and only touch files under the
OBS installation directory; `%APPDATA%\obs-studio\plugin_config\obs-parakeet-captions\`
(models, `speakers.json`, settings) is left intact by install and uninstall.

## Testing in OBS

Before opening a pull request that changes UI, worker, model/download or speaker
behavior, smoke-test in OBS:

1. Install the plugin DLL and `data\obs-plugins\obs-parakeet-captions\` over a
   backup copy of OBS, or use a test checkout.
2. Back up your scene collection and
   `%APPDATA%\obs-studio\plugin_config\obs-parakeet-captions\speakers.json`
   before testing model or speaker changes, then restore them afterwards.
3. Check the filter properties pane: model summary, Model (.gguf) hint,
   **Open model manager…** button, and no native model list or speaker
   rename/merge controls. In **Compute device**, the dropdown lists
   `Auto (first GPU)`, the loaded runtime's GPUs (`CUDA0`, `Vulkan0`,
   `Vulkan1`, …), and `CPU (slow fallback, not for live captions)` last; the
   **Active device** row names the device actually loaded. Auto prefers a
   discrete GPU over an integrated GPU; selecting CPU or an iGPU turns the hint
   and Active device row into warnings; selecting Auto or a GPU restarts the
   worker and updates both the log `device=…` line and the open pane's Active
   device row without reopening the pane. A new filter's **Max line length**
   defaults to 3 s while saved values are preserved. Verify streaming partials
   show the open word and EOU lines commit immediately; with Speaker labels on,
   streaming text keeps EOU cadence (lines may commit unlabelled until
   attribution resolves) and segmented labels transcribe each segment once.
4. In the dialog:
   - Models tab opens, the filter box narrows/restores rows, row states show
     downloaded / in use / partial / missing, and Download/Cancel/Use follow the
     selected row.
   - A real transfer shows live progress; Cancel leaves a resumable partial;
     resuming continues from the partial size; **Use selected model** applies
     the model and restarts the worker.
   - Speakers tab refreshes as voices are learned, inline rename applies to
     later captions, merge keeps the upper row with combined samples, and
     existing caption/SRT text is not rewritten.
   - Removing the filter while the dialog is open closes the dialog cleanly and
     OBS stays responsive.
5. Confirm `check-api` and `check-audio` pass after code changes.

Do not commit test models, local runtime DLLs, build directories, logs or
personal scene files.

## Code guidelines

- Keep the OBS audio callback (`filter_audio`) allocation- and lock-free; model
  and network work belongs on the worker/downloader threads.
- Keep worker state accessed by UI code behind the existing critical sections
  (`pc_worker_speaker_*`, `bank_lock`).
- UI strings in the Qt dialog go through `obs_module_text`; add new keys to
  `data/locale/en-US.ini`.
- Preserve existing settings keys and scene compatibility when adding options.
- Run `openspec validate <change> --strict` and archive completed changes under
  `openspec/changes/archive/` (see `openspec/` for the workflow and specs).
- Keep commits focused; do not commit `.deps/`, `build_x64/`, `dist/`,
  `native/runtime/build/`, downloaded models, API keys or tokens.

## CI

- `.github/workflows/ci.yaml` builds the plugin and runs host tests on Windows
  for pushes and pull requests to `main`.
- `.github/workflows/runtime-compat.yaml` builds, verifies and packages both
  CUDA runtime variants. It is manual (`workflow_dispatch`) and intended for a
  self-hosted Windows GPU runner because GitHub-hosted runners are too slow for
  the multi-architecture fatbin build.
- Workflow actions are pinned to full commit SHAs; keep that when editing
  workflows.

## Security

Please report security issues through GitHub's private vulnerability reporting
for this repository rather than opening a public issue. Do not include secrets,
tokens or private data in issues, logs or test fixtures.

## License

By contributing, you agree that your contributions are licensed under the
GNU General Public License v2.0 (see `LICENSE`). Third-party components and model
licenses are described in `README.md`.
