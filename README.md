# obs-parakeet-captions

Native OBS plugin for live captions transcribed locally by
[parakeet.cpp](https://github.com/mudler/parakeet.cpp). Successor to
[`parakeet-caption-bridge`](../parakeet-caption-bridge), which stays as the
CLI/non-OBS tool.

> **Status: scaffold only.** The plugin currently registers the audio filter,
> which passes audio through and drives a text source. Transcription is
> specified in `openspec/changes/add-obs-caption-plugin` and not implemented yet.

## What it will be

- **`Parakeet Captions`** — an audio filter for any OBS source. Pass-through:
  it never changes what the stream or recording hears.
- **Captions in a text source** — the filter creates (or selects) a standard OBS
  Text (GDI+) source and keeps it in sync with the rolling caption set. Styling
  comes from OBS, and there is no text file and no second process.
- Transcription and streaming live in-process through `parakeet.dll`
  (ABI 11), with the cache-aware EOU model for word-by-word output.

## Requirements

| What | Notes |
| --- | --- |
| Windows 10/11 x64 | verified on Windows 11 |
| OBS Studio 33.0.3 | pinned; a different major needs a rebuild |
| Visual Studio 2022 Build Tools | MSVC x64 + Windows SDK 10.0.26100 |
| CMake 3.28+ | the VS-bundled CMake works |
| CUDA Toolkit 13.5 | **build only** — required to compile the vendored parakeet runtime |
| `parakeet.dll` + a GGUF model | runtime inputs; the DLL is bundled, the model is downloaded or supplied |

Pinned in `buildspec.json`: `obs-studio 33.0.3`, `obs-deps 2026-10-23`.
Qt is not a dependency (`ENABLE_QT=OFF`).

### Runtime

parakeet.cpp is vendored and built from a pinned commit
(`01abde80dd018570f7590bf59fcb46a495e8c0c2`) with its shared libraries renamed
`pkc_ggml*.dll`, so their base names cannot collide with another OBS plugin
shipping `ggml.dll` (obs-localvocal does). The built runtime lands in
`native\runtime\build\bin\` and is copied into
`build_x64\rundir\<config>\obs-parakeet-captions\bin\`; the plugin uses that by
default — no `library_path` needed. Set `library_path` to override it with your
own build.

The runtime directory also carries the DLLs it depends on outside the build
tree: `cublas64_13`, `cublasLt64_13`, `cudart64_13` (CUDA toolkit) and
`vcomp140` (MSVC OpenMP). Together that is roughly **580 MB**, dominated by
`cublasLt64_13.dll` (476 MB), so the release package is large by design.

`PARAKEET_SOURCE_DIR` points the build at a local checkout instead of fetching
the pinned commit (offline builds):

```powershell
pwsh -File native/fetch-runtime.ps1        # clone + pin + patch
cmake --preset windows-x64 -DPARAKEET_SOURCE_DIR=C:/src/obs-parakeet-captions/.deps/parakeet-src
```

## Build

The runtime and the plugin are separate CMake projects on purpose: OBS's
MSVC-only compile options must not leak into CUDA, and the plugin build should
not depend on the runtime's generation state.

```powershell
# 1. source: clone the pinned commit, patch it for embedded use
pwsh -File native/fetch-runtime.ps1

# 2. runtime: parakeet.dll + pkc_ggml*.dll (first build compiles ggml + CUDA)
pwsh -File native/build-runtime.ps1 -Parallel 20

# 3. plugin
$cmake = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
& $cmake --preset windows-x64
& $cmake --build --preset windows-x64 --parallel 20
```

The plugin's post-build step copies the runtime into
`build_x64\rundir\<config>\obs-parakeet-captions\bin\`. If the runtime has not
been built, the copy warns and the plugin still works with an explicit
`library_path`.

Output:

```
build_x64\RelWithDebInfo\obs-parakeet-captions.dll
build_x64\rundir\RelWithDebInfo\            # DLL + locale, ready to copy
```

The first configure fetches `.deps/` (obs-deps ~64 MB, obs-studio source ~18 MB)
and compiles libobs once. Later builds only recompile the plugin.

## Install into OBS

Close OBS, then copy the plugin and its data folder into the OBS install (needs
elevation). OBS resolves a module's data through
`data\obs-plugins\<module>\`, not next to the DLL:

```powershell
$obs = "C:\Program Files\obs-studio"
gsudo cmd /c "copy /Y build_x64\RelWithDebInfo\obs-parakeet-captions.dll ""$obs\obs-plugins\64bit\"""
gsudo cmd /c "xcopy /E /I /Y build_x64\rundir\RelWithDebInfo\obs-parakeet-captions\locale ""$obs\data\obs-plugins\obs-parakeet-captions\locale\"""
```

`build_x64\rundir\RelWithDebInfo` mirrors the tree the template expects, so it
can also be copied over an OBS checkout wholesale for development.

## Verify a build

```powershell
# module entry points must be exported
dumpbin /exports build_x64\RelWithDebInfo\obs-parakeet-captions.dll | Select-String obs_module
```

OBS writes `obs-parakeet-captions loaded` to its log at startup once the plugin
is installed.

Development checks (no OBS needed):

| Command | Checks |
| --- | --- |
| `cmake --build --preset windows-x64 --target check-audio` | ring buffer, downmix, NULL planes |
| `cmake --build --preset windows-x64 --target check-api` | loader error paths |
| `pwsh -File native/check-attrib.ps1` | VAD events, diarization, speaker-attributed streaming (needs the models; see `-Lib/-Bundle/-Clip`) |

## Subtitles (.srt)

Set **Subtitles (.srt)** in the filter properties to a file path and the plugin
writes one cue per committed line, using the model's word timestamps. The file
is rewritten whole on every cue, so a reader never sees a partial entry.

**SRT offset (seconds)** shifts every cue; use it when the recording started
after the filter (set a negative offset for a recording that began later).

## Packaging

```powershell
pwsh -File native/package.ps1
```

Produces `dist\obs-parakeet-captions.zip` containing
`obs-plugins\64bit\obs-parakeet-captions.dll` and
`data\obs-plugins\obs-parakeet-captions\locale\en-US.ini`, which extracts into
the OBS installation root.

## Troubleshooting

| Symptom | Cause | Fix |
| --- | --- | --- |
| `could not load '<path>' (error 127)`, captions never start | Another plugin already has `ggml.dll` loaded — `obs-localvocal` ships its own. Windows resolves DLL imports by base name, so the two builds cannot coexist. | Disable or remove `obs-localvocal` (`obs-localvocal.dll` + `whisper.dll`), or build parakeet statically into this plugin. |
| Model loads but no captions | The source is silent, or speech never pauses (segments are cut at 12 s), or the text source is not in the scene. | Check the source's audio meter; look for `worker: in=… rms=…` in the log. |
| Captions appear in the wrong place | The plugin-created text source keeps its default bottom-centre transform. | Move/scale the `Parakeet Captions` source; or select your own text source in the filter properties. |

## OpenSpec

Planning and progress live in `openspec/`:

```powershell
openspec list                     # active changes and task progress
openspec view                     # dashboard
openspec instructions apply --change add-obs-caption-plugin --json
```

The change `add-obs-caption-plugin` holds the proposal, three capability specs,
the design and the task breakdown. Implement by working through `tasks.md` and
ticking boxes.

## Layout

```
src/plugin-main.c          module entry point and registered objects
data/locale/               plugin strings
cmake/                     obs-plugintemplate build machinery
openspec/                  specs, changes, task tracking
buildspec.json             pinned OBS and obs-deps versions
CMakePresets.json          windows-x64 configure/build presets
```
