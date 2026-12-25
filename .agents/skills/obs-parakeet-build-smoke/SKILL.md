---
name: obs-parakeet-build-smoke
description: Build, test, package and OBS-smoke-test the obs-parakeet-captions Windows plugin and its CUDA/Vulkan runtime variants. Use when asked to build or rebuild the plugin/runtime, run host checks, package CUDA 12.9/13.5 or Vulkan zips, install a build into OBS, or verify UI/worker/model/speaker changes in OBS Studio.
---

# obs-parakeet-captions build / package / OBS smoke

Use for build, test, package, deploy or OBS validation tasks in `obs-parakeet-captions`. Read `AGENTS.md`, `CONTRIBUTING.md` and `README.md` for constraints and current details; this skill is the execution runbook.

## Safety and scope

- Do not rebuild, package, install into OBS or modify the user's scene/profile unless the task asks for it.
- Back up the scene collection and `%APPDATA%\obs-studio\plugin_config\obs-parakeet-captions\speakers.json` before any model/speaker/OBS UI test; restore them afterwards.
- Never commit `.deps/`, `build_x64/`, `dist/`, `native/runtime/build/`, downloaded models, logs, local paths, or local-only helper scripts.
- Do not merge `cuda12.9` and `cuda13.5` packages: both ship `pkc_ggml-cuda.dll` against different CUDA runtime majors.
- Never use `-CudaArchitectures native` for a distributed/release runtime (local GPU only).
- Keep `filter_audio` allocation-/lock-free and pass-through; put non-trivial work on existing worker/downloader threads. UI strings go through `obs_module_text` + `data/locale/en-US.ini`.

## 1. Orient

```powershell
git status --short -b
Get-ChildItem native\runtime\build -Directory -ErrorAction SilentlyContinue | Select-Object Name
```

- Plugin preset: `windows-x64` (`CMakePresets.json`), output `build_x64\RelWithDebInfo\obs-parakeet-captions.dll`.
- Deployed tree: `build_x64\rundir\RelWithDebInfo\obs-parakeet-captions\` (`locale\` + `bin\` runtime).
- Built runtime variants live under `native\runtime\build\<variant>\bin\` (`cuda12.9`, `cuda13.5`, `vulkan`).
- `native\toolchain.ps1` resolves VS/CMake/CUDA/Vulkan SDK; use its `Get-ParakeetCMake` or the CMake path from `CONTRIBUTING.md`.

## 2. Build the plugin

```powershell
$cmake = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
& $cmake --preset windows-x64 -DPKC_RUNTIME_VARIANT=cuda13.5
& $cmake --build --preset windows-x64 --parallel 20
```

- `PKC_RUNTIME_VARIANT` defaults to `cuda13.5`; set it to `cuda12.9` to deploy that runtime into `rundir`.
- The post-build copy warns but does not fail if the selected runtime variant has not been built; the plugin still needs an explicit `library_path` then.

## 3. Host tests

Run from the repo after building (usually `check-api` and `check-audio` at minimum):

```powershell
& $cmake --build build_x64 --config RelWithDebInfo --target check-api check-audio --parallel 20
```

| Target / script | Needs | Checks |
| --- | --- | --- |
| `check-audio` | none | ring buffer, downmix, NULL planes |
| `check-api` | none | loader errors, VAD/utterance parsers, rolling buffer, speaker map/bank, status text |
| `check-sha256` | none | SHA-256 known-answer vectors |
| `check-model-store` | none | licence map, model dir, present/partial/mismatch states |
| `check-catalog` | network | Hugging Face catalogue fetch/parse |
| `native/check-download.ps1` | network | full download, resume, cancel, corruption quarantine (uses scratch dir) |
| `native/check-cuda-arch.ps1 -Variant cuda13.5` / `cuda12.9` | built runtime + `cuobjdump` | cubins/PTX against portable architecture list |
| `native/check-vulkan-runtime.ps1 -Variant vulkan` | built runtime | Vulkan runtime completeness (parakeet + `pkc_ggml-vulkan`, no CUDA DLLs, loader present) |
| `native/check-device-runtime.ps1 -Variant vulkan` | built runtime (+ model/wav for transcription) | runtime device API: lists GPUs/CPU, rejects invalid device, optionally transcribes on each `-Devices` entry and checks active device |
| `native/check-speaker.ps1 -Model <gguf> -ClipA <wav> -ClipB <wav>` | model + clips | encoder fingerprint/separation |
| `native/check-attrib.ps1 -Lib <dll> -Bundle <gguf> -Clip <wav>` | bundle + clip | VAD, diarization, attributed streaming |

`check-speaker.ps1` / `check-attrib.ps1` contain machine-specific defaults; pass explicit paths rather than relying on them.

## 4. Build runtime variants (only if needed)

```powershell
pwsh -File native/fetch-runtime.ps1
pwsh -File native/build-runtime.ps1 -CudaVersion 13.5 -Parallel 20   # -> native\runtime\build\cuda13.5
pwsh -File native/build-runtime.ps1 -CudaVersion 12.9 -Parallel 20   # -> native\runtime\build\cuda12.9
pwsh -File native/build-runtime.ps1 -Backend vulkan -Parallel 20     # -> native\runtime\build\vulkan (needs Vulkan SDK)
pwsh -File native/check-cuda-arch.ps1 -Variant cuda13.5
pwsh -File native/check-cuda-arch.ps1 -Variant cuda12.9
pwsh -File native/check-vulkan-runtime.ps1 -Variant vulkan
```

Portable defaults are selected by toolkit: `cuda13.5` targets `75-virtual,80-virtual,86-real,89-real,90-virtual,120a-real,121a-real`; `cuda12.9` adds pre-Turing PTX (`50,61,70-virtual`) and `121a-real`. Rebuild if a variant is missing or `check-cuda-arch` fails.

## 5. Package

```powershell
pwsh -File native/package.ps1                         # every built variant, fatbins verified
pwsh -File native/package.ps1 -RuntimeVariant cuda13.5
pwsh -File native/package.ps1 -RuntimeVariant cuda12.9,cuda13.5 -SkipBuild
```

Outputs `dist\obs-parakeet-captions-<variant>.zip` plus an extracted directory. Verify the zip contains the plugin DLL, `data\obs-plugins\obs-parakeet-captions\locale\en-US.ini`, the full `bin\` runtime, and at the zip root `LICENSE`, `THIRD_PARTY_NOTICES.md`, `licenses\` (CUDA EULA texts). Report paths, sizes and optionally SHA-256 hashes.

## 6. Install into OBS for smoke testing

Only when requested or required by the task. Close OBS first; copying into `C:\Program Files\obs-studio` needs elevation. Announce the `gsudo` step before running; UAC may prompt.

```powershell
$obs = "C:\Program Files\obs-studio"
gsudo cmd /c "copy /Y build_x64\RelWithDebInfo\obs-parakeet-captions.dll ""$obs\obs-plugins\64bit\"""
gsudo cmd /c "xcopy /E /I /Y build_x64\rundir\RelWithDebInfo\obs-parakeet-captions ""$obs\data\obs-plugins\obs-parakeet-captions\"""
```

Copying only the DLL leaves `parakeet.dll`/runtime missing. Copying both `locale\` and `bin\` is required. Confirm `obs-parakeet-captions loaded` in the OBS log at startup.

## 7. OBS smoke checklist

Use the real OBS UI; keep test scenes clean and screenshot-safe (no local usernames/paths).

- [ ] OBS starts; log says `obs-parakeet-captions loaded`; plugin/filter appears on an audio source.
- [ ] Filter properties show groups **Model / Captioning / Speaker labels / Subtitles / Model manager / Status**; native pane has summary + **Open model manager…**, not a native model list or speaker rename/merge controls.
- [ ] Status rows read correctly: `Capture: ● Active (<source>)`/`○ Inactive`, `Mode: streaming (EOU)` (or attributed/segmented), worker status, `Download:` state. Speaker-label inputs are disabled until **Speaker labels** is ticked.
- [ ] Compute device dropdown lists `Auto (first GPU)`, runtime GPUs (`CUDA0` / `Vulkan0`, `Vulkan1`, …), then `CPU (slow fallback, not for live captions)`; `Active device:` names the loaded device and refreshes automatically when an open pane's worker restarts; CPU shows the warning hint + active-row warning; Auto/GPU selection restarts the worker and updates `device=…` in the OBS log. When another Parakeet filter is active, device changes defer to the next OBS start.
- [ ] **Models** tab: opens, filter box narrows/restores rows, columns/state show downloaded/in use/partial/missing, Download/Cancel/Use enable correctly for selected row.
- [ ] Real transfer (when testing downloads): progress updates live; Cancel leaves a resumable `.part`; resuming continues; **Use selected model** applies and restarts the worker; corrupt digest quarantines `.bad`.
- [ ] **Speakers** tab: refreshes while open; double-click rename + Enter applies to later captions; select two rows + **Merge selected into the upper one** keeps upper name/sample count; old captions/SRT unchanged.
- [ ] Removing the filter while the dialog is open closes the dialog cleanly and OBS stays responsive.
- [ ] Live captions stream word-by-word into the selected/created text source; no stale backlog after model switch; worker `dropped` count stays constant during a session.
- [ ] Restore the scene collection and `speakers.json`; remove test downloads/models; leave OBS in the requested state (usually closed or as the user left it).

## 8. Report back

Summarize: commands/build targets run, test results, runtime variant(s), package paths and hashes/sizes, what was installed or smoke-tested, and any cleanup/backup restore done. Call out skipped checks (e.g. no GPU/network/OBS) explicitly.
