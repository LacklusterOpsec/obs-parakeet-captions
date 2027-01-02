<p align="center">
  <img src="docs/neighborhoodwatch.png" width="280" alt="Neighborhood watch sign">
</p>

# obs-parakeet-captions

[![License: GPL v2](https://img.shields.io/badge/License-GPLv2-blue.svg)](LICENSE)
[![Latest release](https://img.shields.io/github/v/release/LacklusterOpsec/obs-parakeet-captions?sort=semver)](https://github.com/LacklusterOpsec/obs-parakeet-captions/releases)
[![OBS Studio](https://img.shields.io/badge/OBS%20Studio-33.0.3-302E31?logo=obsstudio&logoColor=white)](https://obsproject.com/)
[![Platform](https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-0078D6?logo=windows&logoColor=white)](#requirements)
[![CUDA](https://img.shields.io/badge/CUDA-12.9%20%7C%2013.5-76B900?logo=nvidia&logoColor=white)](#cuda-compatibility)
[![Vulkan](https://img.shields.io/badge/Vulkan-supported-AC162C)](#cuda-compatibility)

Local, fully offline live captions for OBS Studio — transcribe any audio source
in-process with NVIDIA Parakeet models on CUDA or Vulkan, with no cloud dependency, no second
process and no text-file bridge. Optional on-device speaker labels, model-based
VAD, SRT export and a built-in model manager make it useful for streams,
recordings and accessibility without sending audio anywhere.

> **Status: working.** The filter transcribes in-process with
> `parakeet.dll` (ABI 11), writes word-by-word captions to a text source, and
> downloads models from inside OBS. The runtime is bundled, so it coexists with
> other plugins that ship `ggml.dll`.
>
> **Tested on:** Windows 11 x64, OBS Studio 33.0.3 and 33.1.0, NVIDIA GeForce RTX 5060 Ti
> and Intel Graphics, with the CUDA 13.5.1, CUDA 12.9.2 and Vulkan runtime
> variants (including the compute-device picker on `CUDA0`, `Vulkan0` and
> `Vulkan1`).

## Table of contents

- [Install (release package)](#install-release-package)
- [What it is](#what-it-is)
- [Screenshots](#screenshots)
- [Requirements](#requirements)
- [Build from source (developers)](#build-from-source-developers)
- [Models](#models)
- [Speech detection (VAD)](#speech-detection-vad)
- [Speaker labels](#speaker-labels)
- [Subtitles (.srt)](#subtitles-srt)
- [Packaging](#packaging)
- [Settings pane](#settings-pane)
- [Troubleshooting](#troubleshooting)
- [OpenSpec](#openspec)
- [Contributing](#contributing)
- [License](#license)
- [Layout](#layout)

## Install (release package)

**For users:** download a release setup EXE (or zip), install/extract it into
the OBS installation root, and restart OBS. You do **not** need Visual Studio,
CMake, Python or the CUDA toolkit.

1. Download one package from [Releases](https://github.com/LacklusterOpsec/obs-parakeet-captions/releases):
   - `obs-parakeet-captions-0.4.0-cuda13.5-setup.exe` (~478 MB) — modern CUDA
     variant for Turing (GTX 16 / RTX 20) and newer on driver R580+. Try this
     first on a current NVIDIA system.
   - `obs-parakeet-captions-0.4.0-cuda12.9-setup.exe` (~587 MB) — wide CUDA
     variant for Maxwell / Pascal / Volta through Blackwell on driver 528.33+.
   - `obs-parakeet-captions-0.4.0-vulkan-setup.exe` (~8 MB) — Vulkan variant
     for NVIDIA, AMD or Intel GPUs with a Vulkan 1.3-capable driver; uses the
     system Vulkan loader (`vulkan-1.dll`) instead of shipping CUDA DLLs.
   - Zip packages (`obs-parakeet-captions-cuda13.5.zip`, `-cuda12.9.zip`,
     `-vulkan.zip`) are also provided for manual extraction.
2. Close OBS. Run the setup EXE: it detects the OBS installation from the
   registry (default `C:\Program Files\obs-studio`), refuses to install while
   `obs64.exe` is running, and replaces that variant's plugin and runtime files.
   Installing a different variant upgrades the same entry and removes stale
   runtime DLLs. The installer and uninstaller **never** touch user data under
   `%APPDATA%\obs-studio\plugin_config\obs-parakeet-captions\` (models,
   `speakers.json`, saved settings); uninstalling removes only the plugin
   payload under the OBS installation folder.

   To install manually instead, close OBS and extract a zip into the OBS
   installation root (default `C:\Program Files\obs-studio`), merging/overwriting
   folders so `obs-plugins\64bit\` and
   `data\obs-plugins\obs-parakeet-captions\` land in the right place. Extracting
   into `Program Files` needs elevation.
3. Start OBS. Add **Parakeet Captions** as a filter on any audio source, then
   download a model with **Open model manager…** (or point **Model** at a local
   `.gguf` file). Models are not bundled in any package; nothing is downloaded
   until you choose one. Every package includes `LICENSE`,
   `THIRD_PARTY_NOTICES.md` and NVIDIA's CUDA EULA texts.

Developers building locally: see [Build from source](#build-from-source-developers).

## What it is

- **`Parakeet Captions`** — an audio filter for any OBS source. Pass-through:
  it never changes what the stream or recording hears.
- **Captions in a text source** — the filter creates (or selects) a standard OBS
  Text (GDI+) source and keeps it in sync with the rolling caption set. Styling
  comes from OBS, and there is no text file and no second process.
- Transcription and streaming live in-process through `parakeet.dll`
  (ABI 11), with the cache-aware EOU model for word-by-word output.

## Screenshots

<p align="center">
  <img src="docs/screenshots/filter-pane.png" width="600" alt="Parakeet Captions filter properties"><br>
  <sub><b>Filter properties</b> — model, captioning, speaker-label and subtitle settings with live status.</sub>
</p>

| Models and Speakers — Models | Models and Speakers — Speakers |
| :---: | :---: |
| <img src="docs/screenshots/model-manager-models.png" width="460" alt="Models tab sorted by Speed / Quality"><br><sub><b>Models</b> — catalogue sorted by Speed / Quality, with size, licence and local state.</sub> | <img src="docs/screenshots/model-manager-speakers.png" width="460" alt="Speakers tab"><br><sub><b>Speakers</b> — review, rename and merge enrolled voices.</sub> |

## Requirements

| What | Needed for | Notes |
| --- | --- | --- |
| Windows 10/11 x64 | use + build | verified on Windows 11 |
| OBS Studio 33.0.3 | use + build | pinned for builds; 33.1.0 also smoke-tested. A different major needs a rebuild |
| GPU | required for live captions | NVIDIA GPU for the CUDA variants, or any Vulkan-capable NVIDIA / AMD / Intel GPU for the Vulkan variant. The CPU fallback is for troubleshooting only and is not fast enough for live captions; see below |
| GPU driver | GPU use | CUDA 13.x (R580+) for `cuda13.5`, CUDA 12.x (Windows 528.33+) for `cuda12.9`, or a Vulkan 1.3-capable driver for `vulkan`; see [GPU compatibility](#cuda-compatibility) |
| Visual Studio 2022 Build Tools | **build only** | MSVC x64 + Windows SDK 10.0.26100 |
| CMake 3.28–3.30 | **build only** | the VS-bundled CMake works |
| CUDA Toolkit 12.9.x / 13.5.x | **build only** | for the corresponding runtime variant (`cuda12.9` / `cuda13.5`); released packages ship the CUDA runtime DLLs |
| A GGUF model | use | download it in **Open model manager…**, or point **Model** at a local file |
| Optional: VAD model | use | `silero-vad-f16.gguf`, or the bundle's `vad` component — model-based speech detection |
| Optional: diarization model | use | `nemotron-3-diarization-q8_0.gguf`, or the bundle's `diar` component — speaker attribution |
| Optional: speaker encoder | use | the bundle's `voice` component, or a standalone voice-detect GGUF — stable speaker identity |

The released package needs **no** CUDA toolkit, no Visual Studio, no Python and
no separate runtime folder: it carries `parakeet.dll`, `pkc_ggml*.dll` and its
runtime dependencies (CUDA/OpenMP redistributables for CUDA zips; the Vulkan
zip needs the system `vulkan-1.dll` loader from the GPU driver).

**No usable GPU?** A CPU fallback is built in, but it is **not fast enough for
live captions** and exists only to confirm the plugin works or diagnose a
runtime/GPU problem. It is listed last as **CPU (slow fallback, not for live
captions)** in the **Compute device** dropdown (or set `PARAKEET_DEVICE=cpu`
before launching OBS, or let the runtime fall back when no GPU device is
usable). Selecting CPU shows a warning in the pane and on the Active device
row. The CPU path is compiled with `/arch:AVX2`; if you experiment with it,
prefer a small model such as `realtime_eou_120m-v1-q8_0` or
`tdt_ctc-110m-q8_0`. For real captioning, use a CUDA or Vulkan variant on a GPU.

Pinned in `buildspec.json`: `obs-studio 33.0.3`, `obs-deps 2026-10-23`.
The properties pane stays native, while the **Models and Speakers** window is a
Qt dialog (`ENABLE_QT=ON`, `ENABLE_FRONTEND_API=ON`). It links Qt 6.11.1 from
the obs-deps Qt tree already under
`.deps/obs-studio-33.0.3/.deps/obs-deps-qt6-2026-10-23-x64/` (`Qt6_DIR` in the
`windows-x64` preset). The plugin ships **no** Qt DLLs: at runtime it uses the
`Qt6Core`, `Qt6Gui` and `Qt6Widgets` DLLs and `obs-frontend-api.dll` installed
with OBS 33.0.3. A different OBS/Qt version needs a rebuild against its Qt
headers and import libraries.

### Runtime

parakeet.cpp is vendored and built from a pinned commit
(`01abde80dd018570f7590bf59fcb46a495e8c0c2`) with its shared libraries renamed
`pkc_ggml*.dll`, so their base names cannot collide with another OBS plugin
shipping `ggml.dll` (obs-localvocal does). Each toolkit builds into its own
variant directory, `native\runtime\build\<variant>\bin\` (`cuda12.9`,
`cuda13.5`, `vulkan`); the plugin's post-build copy takes the variant selected by
`PKC_RUNTIME_VARIANT` (default `cuda13.5`; set `vulkan` for the Vulkan runtime) into
`build_x64\rundir\<config>\obs-parakeet-captions\bin\`. The installed plugin uses
that runtime by default — no `library_path` needed. Set `library_path` to
override it with your own build.

Each runtime directory also carries the DLLs it depends on outside the build
tree: `cublas64_<major>`, `cublasLt64_<major>`, `cudart64_<major>` (CUDA toolkit;
`_12` or `_13`) and `vcomp140` (MSVC OpenMP). Together with the portable fatbin
that is roughly **675 MB** (`cuda13.5`) or **970 MB** (`cuda12.9`) installed per
variant, dominated by `cublasLt64_*.dll` (~441–638 MB), so the release
packages are large by design.

<details>
<summary>GPU backend compatibility (CUDA and Vulkan) and runtime build details</summary>

### CUDA compatibility

Two separate runtime variants are built because no single toolkit covers every
NVIDIA GPU:

| | **`cuda12.9`** (CUDA 12.9.x, wide) | **`cuda13.5`** (CUDA 13.5.x, modern) |
| --- | --- | --- |
| Maxwell / Pascal / Volta (`sm_50`–`sm_70`) | PTX (`50-virtual`, `61-virtual`, `70-virtual`) | not supported by CUDA 13 |
| Turing / Ampere data center / Hopper (`sm_75`, `sm_80`, `sm_90`) | PTX | PTX |
| Ampere consumer / Ada (`sm_86`, `sm_89`) | cubin | cubin |
| Blackwell consumer / GB10 (`sm_120a`, `sm_121a`) | cubin | cubin |
| Driver requirement | CUDA 12.x minor-version floor: Windows 528.33+ (matched 12.9 driver ~R575/R576) | CUDA 13.x floor R580+; full 13.5 features/new platforms need R620+ |

CUDA 12.9 is the last 12.x toolkit with offline compilation for Maxwell,
Pascal and Volta, and it also adds Blackwell `sm_121a`; CUDA 12.8 is not used
because it lacks `sm_121a`. CUDA 13.5 drops pre-Turing GPUs but adds the newest
13.5 platforms. PTX paths rely on driver JIT; on older drivers within a major
family, use a driver from the toolkit's matching branch or newer for PTX-heavy
setups.

Realtime EOU benchmark (RTX 5060 Ti, `realtime_eou_120m-v1-q8_0`, 22.4 s clip):

- `cuda13.5` (CUDA 13.5.1): ≈ 11–13× real time
- `cuda12.9` (CUDA 12.9.2): ≈ 10.5× real time after warm-up

`native/build-runtime.ps1` chooses the portable architecture list for the
selected toolkit when `-CudaArchitectures` is omitted. A development build can
target only the local GPU for speed:

```powershell
pwsh -File native/build-runtime.ps1 -CudaVersion 13.5 -CudaArchitectures native
```

Use the portable default for anything you distribute. Verify an artefact with:

```powershell
pwsh -File native/check-cuda-arch.ps1 -Variant cuda13.5
pwsh -File native/check-cuda-arch.ps1 -Variant cuda12.9
# or for a build-GPU-only development artefact:
pwsh -File native/check-cuda-arch.ps1 -Dll native\runtime\build\cuda13.5\bin\pkc_ggml-cuda.dll -Expected 120a
```

The check prints the embedded cubins/PTX and fails if any requested
architecture is missing. The **Runtime Compatibility** GitHub workflow is
manual (`workflow_dispatch`): dispatch it with a self-hosted Windows GPU runner
label for real-device builds; it builds both variants in a matrix, verifies
each fatbin, builds the plugin, and optionally uploads
`obs-parakeet-captions-cuda12.9.zip` and
`obs-parakeet-captions-cuda13.5.zip`. It is not triggered on push because a
GitHub-hosted 4-core Windows runner took over 3 hours for one 7-arch fatbin.
The CPU path is compiled with `/arch:AVX2`.

### Vulkan compatibility

The `vulkan` variant uses parakeet.cpp's Vulkan backend (`GGML_VULKAN` /
`PARAKEET_GGML_VULKAN`) and needs a Vulkan 1.3-capable driver plus the system
Vulkan loader (`vulkan-1.dll`). It works on NVIDIA, AMD and Intel GPUs; ops a
Vulkan backend lacks fall back to CPU. It ships no CUDA runtime DLLs and is
built against the LunarG Vulkan SDK (`glslc`, headers, `vulkan-1.lib`).
Pick a specific GPU in the filter's **Compute device** dropdown (`Vulkan0`,
`Vulkan1`, …), or set `PARAKEET_DEVICE=Vulkan0` for direct runtime tests; on a
machine without Vulkan it falls back to the CPU backend. Upstream marks Vulkan
as supported but not CI-exercised, so treat it as the compatibility variant
rather than the primary tested path.

</details>

<details>
<summary>Realtime EOU benchmark and latency tuning</summary>

### Realtime EOU latency

With the `realtime_eou_120m-v1` model on the CUDA backend, streaming runs many
small chunks. Measured on the development RTX 5060 Ti with the q8_0 model:
model load ~0.25 s, a 22.4 s clip processed in ~1.7 s (about 13x real time), and
words finalized roughly 0.2–0.6 s after they are spoken. The f16 file in the
same harness was slower (~6x real time, ~3.7 s for the clip) and larger, so
q8_0 is the better choice on this GPU. The worker log line
`worker: in=… out=… words=… lines=… dropped=… idle=…` shows whether audio is
keeping up: `dropped` should stay constant during a session, and `in`/`out`
should track wall-clock seconds. If captions feel late:

- Check the **Active device** row in the filter properties: it should name a
  discrete GPU (`CUDA0`, `Vulkan0`, …) when available, and the OBS log records
  `worker: model loaded (… device=CUDA0)` or similar. CPU is a troubleshooting
  fallback only and is not fast enough for live captions; an integrated GPU is
  also slower than a discrete one.
- Avoid running several transcription plugins or several Parakeet filters on
  the GPU at once: each Parakeet filter loads its own model copy and workers
  contend for one GPU backend/VRAM.
- **Max line length** defaults to **3 s** for new filters (existing saved
  values stay unchanged). Lower it to 2 s when speech is continuous so lines
  roll over sooner.
- A restarted worker discards stale audio queued for the previous model and
  trims startup backlog to the most recent ~0.5 s after model load/warm-up, so
  after a model switch the first words come from recent audio.
- Streaming partials include the currently open word as soon as the runtime
  emits its tokens; an `<EOU>` commits the line immediately with the trailing
  word included rather than waiting out a fixed grace period. Stream sessions
  are pre-warmed after model load to move one-time graph/cache setup out of the
  first live utterance.
- Caption text updates are coalesced on the UI thread so slow text rendering
  does not stall audio feeding.

</details>

`PARAKEET_SOURCE_DIR` points the build at a local checkout instead of fetching
the pinned commit (offline builds):

```powershell
pwsh -File native/fetch-runtime.ps1        # clone + pin + patch
cmake --preset windows-x64 -DPARAKEET_SOURCE_DIR=C:/path/to/obs-parakeet-captions/.deps/parakeet-src
```

## Build from source (developers)

Only needed for development or packaging; release users should use
[Install (release package)](#install-release-package).

The runtime and the plugin are separate CMake projects on purpose: OBS's
MSVC-only compile options must not leak into CUDA, and the plugin build should
not depend on the runtime's generation state.

```powershell
# 1. source: clone the pinned commit, patch it for embedded use
pwsh -File native/fetch-runtime.ps1

# 2. runtime: parakeet.dll + pkc_ggml*.dll (first build compiles ggml + GPU backend)
#    Build whichever toolkit variants are installed (repeat per toolkit):
pwsh -File native/build-runtime.ps1 -CudaVersion 13.5 -Parallel 20   # -> build\cuda13.5
pwsh -File native/build-runtime.ps1 -CudaVersion 12.9 -Parallel 20   # -> build\cuda12.9
pwsh -File native/build-runtime.ps1 -Backend vulkan -Parallel 20     # -> build\vulkan (needs Vulkan SDK)

# 3. plugin (select which runtime variant is copied into rundir for deployment)
$cmake = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
& $cmake --preset windows-x64 -DPKC_RUNTIME_VARIANT=cuda13.5
& $cmake --build --preset windows-x64 --parallel 20
```

The plugin's post-build step copies the selected runtime variant into
`build_x64\rundir\<config>\obs-parakeet-captions\bin\`. If that runtime variant
has not been built, the copy warns and the plugin still works with an explicit
`library_path`.

Output:

```
build_x64\RelWithDebInfo\obs-parakeet-captions.dll
build_x64\rundir\RelWithDebInfo\            # DLL + locale, ready to copy
```

The first configure fetches `.deps/` (obs-deps ~64 MB, obs-studio source ~18 MB)
and compiles libobs once. Later builds only recompile the plugin.

### Install a local build into OBS (developers)

Close OBS, then copy the plugin and its data folder into the OBS install (needs
elevation). OBS resolves a module's data through
`data\obs-plugins\<module>\`, not next to the DLL:

```powershell
$obs = "C:\Program Files\obs-studio"
gsudo cmd /c "copy /Y build_x64\RelWithDebInfo\obs-parakeet-captions.dll ""$obs\obs-plugins\64bit\"""
gsudo cmd /c "xcopy /E /I /Y build_x64\rundir\RelWithDebInfo\obs-parakeet-captions ""$obs\data\obs-plugins\obs-parakeet-captions\"""
```

The second command copies `locale\` **and** `bin\` (the runtime). Copying only
the DLL leaves the plugin without `parakeet.dll` and captions will not start;
the log names the missing path.

`build_x64\rundir\RelWithDebInfo` mirrors the tree the template expects, so it
can also be copied over an OBS checkout wholesale for development.

### Verify a build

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
| `cmake --build --preset windows-x64 --target check-api` | loader error paths, VAD/utterance JSON parsers, rolling buffer, speaker map, speaker bank |
| `pwsh -File native/check-speaker.ps1 -Model <bundle> -ClipA <wav> -ClipB <wav>` | encoder fingerprint, embedding dimension, same-voice vs different-voice separation |
| `cmake --build --preset windows-x64 --target check-sha256` | SHA-256 known-answer vectors |
| `cmake --build --preset windows-x64 --target check-model-store` | licence map, model directory, present/partial/mismatch states |
| `cmake --build --preset windows-x64 --target check-catalog` | Hugging Face tree fetch and parse (needs network) |
| `pwsh -File native/check-download.ps1` | full download, resume, cancel+resume, corruption quarantine (needs network) |
| `pwsh -File native/check-attrib.ps1` | VAD events, diarization, speaker-attributed streaming (needs the models; see `-Lib/-Bundle/-Clip`) |
| `pwsh -File native/check-cuda-arch.ps1 -Variant cuda13.5` | cubins/PTX in `pkc_ggml-cuda.dll` against the variant's portable architecture list (`cuda12.9` adds the pre-Turing virtual architectures and `121a-real`) |
| `pwsh -File native/check-vulkan-runtime.ps1 -Variant vulkan` | checks the Vulkan runtime has `parakeet.dll` + `pkc_ggml-vulkan.dll`, no CUDA DLLs, and a system Vulkan loader |
| `pwsh -File native/check-device-runtime.ps1 -Variant vulkan` | checks the runtime device API: enumerates GPUs + CPU, rejects an invalid device, and with `-Model`/`-Wav` transcribes on each selected device (`-Devices Vulkan0,Vulkan1,cpu`) |

## Models

The filter's properties open the **Models and Speakers** window, whose **Models**
tab lists every model published in
[`mudler/parakeet-cpp-gguf`](https://huggingface.co/mudler/parakeet-cpp-gguf)
with its family, size, licence and local state, plus a filter box and **Refresh
list**. The table opens sorted best-first by a heuristic **Speed / Quality**
balance score (0–10; hover a row for its speed/quality split and the tooltip
caveats), and every column header is clickable for sorting. Local `.gguf` files
that are not in the catalogue stay listed when the catalogue is unavailable. Nothing is downloaded until you select a model and
press **Download**; transfers resume from a `.part` file, show live bytes,
percentage and a progress bar while the window is open, can be cancelled
(leaving the partial file resumable), and verify the SHA-256 published by
Hugging Face. A mismatch is quarantined as `.bad`, never loaded.

Files land in `%APPDATA%\obs-studio\plugin_config\obs-parakeet-captions\models\`
(the path is shown in the properties and in the warning when the catalogue is
unavailable). **Use selected model** sets the filter's model path to the
selected file and restarts transcription; the dialog stays open and the native
properties show the new path when reopened. Downloaded models stay out of the
package.

The plugin only ever *adds* files there: it never deletes a `.gguf`, and it
refuses to overwrite an existing one — if a different file already has that
name, the download stops and says so. If you keep your models elsewhere, that
folder may be a directory junction (for example
`mklink /J …\models K:\models`); note that recursive deletes follow junctions, so
remove the link itself (`rmdir` without `/s`) rather than the contents.

| Family | Licence |
| --- | --- |
| `tdt-*`, `ctc-*`, `rnnt-*`, `tdt_ctc-*` | CC-BY-4.0 (NVIDIA) |
| `realtime_eou_*` | NVIDIA Open Model License |
| `nemotron-*` | OpenMDW-1.1 (NVIDIA) |
| `ultra-*`, `redux-*` | CC-BY-4.0 — credit Moondream and NVIDIA |
| `phonon-*` | CC-BY-4.0 — credit Fermion Research and NVIDIA |
| `silero-vad-*` | MIT (Silero Team) |
| `parakeet-bundle-*` | one licence per component; see the repository |

Prefer the command line? The same files work with the Hugging Face CLI:

```powershell
hf download mudler/parakeet-cpp-gguf realtime_eou_120m-v1-q8_0.gguf `
  --local-dir "$env:APPDATA\obs-studio\plugin_config\obs-parakeet-captions\models"
```

and then set **Model** to that file. `native/check-download.ps1` exercises the
in-app downloader against the real repository (full transfer, resume, cancel,
and corruption quarantine).

## Speech detection (VAD)

Segmented models cut captions on an RMS gate by default. Set **VAD model** to a
VAD GGUF (or leave it empty to use the ASR bundle's `vad` component) and the
plugin segments on the model instead:

- Events are reported late, so the worker keeps a **30 s rolling buffer** at
  16 kHz and slices each `start…end` region by its timestamps — a start that
  arrives after the audio still includes it.
- Regions shorter than **200 ms** are dropped (logged as `VAD dropped a NNN ms
  region`), and a turn that never pauses is cut at **Max line length**.
- With no VAD model, or if the model fails to load or feed, the plugin logs the
  reason and keeps the energy gate. Captions never stop because of VAD.

## Speaker labels

Enable **Speaker labels** and set **Diarization model** (or use the bundle's
`diar` component). Captions are prefixed `Speaker N: …`.

> **Speaker labels add compute and attribution latency.** Streaming models keep
> the low-latency EOU text path active; diarization and speaker identity run
> asynchronously and may resolve a line after it commits, leaving that line
> unlabelled rather than delaying text or rewriting caption/SRT history.
> Segmented models transcribe each finished segment once and attribute it from
> incremental diarization instead of re-transcribing a 15 s context window per
> line. Leave **Speaker labels** off for the fastest live captions.

Identity comes from the **speaker encoder**, not from the model's diarization
index: each utterance's audio is embedded and matched against a bank of voices,
so a label follows the person even when the model renumbers speakers. The
standard bundle ships a `voice` component; a standalone encoder can be set with
**Speaker encoder**. Without one, labels fall back to the index mapping and the
status says `labels: index mode` — on a three-voice test that produced no usable
labels at all (0 of 36 cues), so use an encoder for conversations.

- **Threshold** (`speaker match threshold`): default **0.45**. Measured with the
  bundle's `voicedetect` encoder: the same voice across different phrases scores
  ~0.50 (0.88 s phrases included), a different voice ~0.15. Raise it when two
  people merge, lower it when one person splits.
- **Short utterances** (under 0.5 s) are not embedded; they continue the current
  turn when the gap is under 1.5 s and are otherwise left unlabelled rather than
  borrowing a model index.
- **Streaming models** keep the EOU stream for text and run streaming
  diarization plus speaker embedding on a separate attribution path; **Speaker
  label latency** (`very low` = 0.64 s by default) tunes diarization input
  latency/cost. Lines whose speaker is not resolved by commit time stay
  unlabelled, and later lines use the resolved identity. **Segmented models**
  transcribe the finished segment once and look up its speaker from the same
  continuous diarization stream, avoiding per-segment 15 s ASR re-transcription.
  Older runtime DLLs without streaming diarization fall back to
  `sas_stream_*` / `transcribe_and_diarize_json`.
- Consecutive utterances from the same speaker with a gap under **1.5 s** extend
  the previous line instead of repeating the label.
- Labels stay off until a **second distinct voice** is enrolled, so a monologue
  is never prefixed; the status says `labels off: single speaker`.

Enrolled voices persist in
`%APPDATA%\obs-studio\plugin_config\obs-parakeet-captions\speakers.json`, tagged
with the encoder's family and weights hash: the same encoder reuses the names
after a restart, a different family starts empty and says so, and different
weights of the same family load with a warning.

### Naming and merging

With identity active, open the model manager and switch to its **Speakers** tab.
It lists every voice enrolled in the current session with its name, sample
count and last match score, and refreshes automatically as new voices are
enrolled while the tab is open. Two actions:

- **Rename inline**: double-click a name, type the new one and press Enter. The
  name is written into the speaker's bank entry, so every later line uses it,
  and persists immediately.
- **Merge**: select two rows and press **Merge selected into the upper one**. It
  folds the lower entry into the upper one with a sample-weighted centroid and
  keeps the upper row's name. Use it when one person was enrolled twice; merging
  also frees a slot at the 16-speaker cap.

Neither action rewrites history: caption lines already shown and SRT cues
already written keep their text, because the subtitle file is a record of what
was said and displayed. Raising the threshold before merging is usually the
better fix when two different people were merged by mistake.

Labels travel with the caption line, so SRT cues carry the same `Speaker N:`
prefix as the on-screen text.

## Subtitles (.srt)

Set **Subtitles (.srt)** in the filter properties to a file path and the plugin
writes one cue per committed line, using the model's word timestamps. The file
is rewritten whole on every cue, so a reader never sees a partial entry.

**SRT offset (seconds)** shifts every cue; use it when the recording started
after the filter (set a negative offset for a recording that began later).

## Packaging

```powershell
pwsh -File native/package.ps1
# one variant only:
pwsh -File native/package.ps1 -RuntimeVariant cuda13.5
```

With no `-RuntimeVariant`, every built variant under `native/runtime/build/`
is packaged separately and each fatbin is verified first:

```
dist\obs-parakeet-captions-cuda12.9.zip   # wide: Maxwell/Pascal/Volta through Blackwell
                                          # ~704 MB zip, ~970 MB installed
dist\obs-parakeet-captions-cuda13.5.zip   # modern: Turing through Blackwell, CUDA 13.5
                                          # ~505 MB zip, ~675 MB installed
dist\obs-parakeet-captions-vulkan.zip     # Vulkan backend for NVIDIA/AMD/Intel
                                          # ~19 MB zip, ~74 MB installed
```

Each zip contains the plugin, the locale data, and that variant's complete
runtime under `data\obs-plugins\obs-parakeet-captions\bin\` (dominated by
`cublasLt64_*.dll` for CUDA; `pkc_ggml-vulkan.dll` for Vulkan), plus `LICENSE`,
`THIRD_PARTY_NOTICES.md` and the NVIDIA CUDA EULA texts under `licenses\` at the
zip root. Extract the package you need into the OBS installation root; no models
are included. Variants cannot be merged into one folder because each provides
its own `pkc_ggml*.dll` backend under the same runtime DLL base names.

### Setup installers (Inno Setup 6)

Install Inno Setup 6 (`winget install JRSoftware.InnoSetup`), then wrap the
staged packages from `native/package.ps1` into per-variant setup EXEs:

```powershell
pwsh -File native/build-installer.ps1
# one variant only:
pwsh -File native/build-installer.ps1 -RuntimeVariant cuda13.5
```

Outputs land in `dist\installers\` as
`obs-parakeet-captions-<version>-<variant>-setup.exe`. The script uses
`native/installer.iss`, detects `ISCC.exe` from PATH, `%LOCALAPPDATA%\Programs`
or Program Files, and accepts `-Version` / `-ISCC` overrides. The installer
writes only beneath the OBS installation directory (`{app}`) and preserves
`%APPDATA%\obs-studio\plugin_config\obs-parakeet-captions\` (models,
`speakers.json`, settings). For an unprivileged layout test, pass `/CURRENTUSER`
on the command line with `/DIR=<temp OBS folder>`.

## Settings pane

The filter's properties are grouped by purpose: **Model**, **Captioning**,
**Speaker labels**, **Subtitles**, **Model manager** and **Status**.

- Speaker-label fields (diarization model, speaker encoder, threshold, latency)
  are disabled until **Speaker labels** is ticked, and say they are optional.
  The group warns that speaker labels add compute/attribution latency, that
  streaming text keeps EOU cadence and may commit unlabelled before attribution
  resolves, and that leaving labels off is fastest.
- Sliders state their range in the label ("Caption lines (1-5)", "SRT offset
  (seconds, -30 to 30)").
- Optional paths say what blank does: **parakeet.dll** uses the bundled runtime,
  **VAD** uses the bundle's VAD component or the energy gate, diarization and
  speaker encoder use the bundle's components, and an empty **Subtitles** path
  writes no SRT.
- **Compute device** in the **Model** group lists `Auto (first GPU)`, every GPU
  the loaded runtime reports (`CUDA0 — …` for CUDA; `Vulkan0 — …`,
  `Vulkan1 — …` for Vulkan), and **CPU (slow fallback, not for live captions)**
  last. **Auto** prefers the first discrete GPU (`gpu`) and uses an integrated
  GPU (`igpu`) only when no discrete GPU is reported. The **Active device** row
  shows the device the worker actually loaded (for example
  `Active device: CUDA0`) and updates by itself when an open pane finishes a
  worker restart. Changing the dropdown restarts this filter's worker on the
  new device when no other Parakeet filter is active; if another Parakeet filter
  is using the runtime, restart OBS to apply the saved choice. Selecting CPU or
  an integrated GPU turns the hint and Active device row into warning text
  (CPU is not fast enough for live captions; a discrete GPU is faster than an
  iGPU).
- **Status** is four labelled rows: `Capture:` (● Active (source) / ○
  Inactive), `Mode:` (streaming (EOU), streaming (EOU) + labels,
  speaker-attributed streaming fallback, or segmented with + VAD / + labels),
  `Status:` (the worker's state) and
  `Download:` (Idle, Running with MB and %, Cancelled … resumable, Done, or
  Failed with the reason). In the Status group only failures use warning/error
  colour; the Compute device warning is described above. Internal ABI versions
  are not shown; they are written to the OBS log.
- The model folder is shown in the **Model** group, beside the model path. Its
  hint says a local `.gguf` can be pointed at there, or one downloaded in the
  model manager can be applied with **Use selected model**.
- **Model manager** in the native pane is a one-line summary (`Models: N
  downloaded of M in catalogue`, plus any extra local files) and an **Open model
  manager…** button. The button opens one window owned by OBS's main window,
  with **Models** and **Speakers** tabs; closing it does not close the
  properties. Destroying the filter closes the window.
- The **Models** tab has the catalogue table with columns **Model**, **Family**,
  **Size**, **Speed / Quality**, **Licence** and **State**, a filter box and
  **Refresh list**. It opens sorted best-first by the heuristic **Speed /
  Quality** balance score; click any header to toggle ascending/descending
  order. Its **Download**, **Cancel** and **Use selected model** buttons sit in
  one row and enable according to the selected row (Download only for an absent
  catalogue entry while idle, Cancel only while a transfer runs, Use only when
  the file is on disk). It polls four times a second while visible, so progress
  and row state update without pressing anything. **Speakers** holds rename and
  merge and is the only place those actions live; the **Speaker labels** group
  keeps only the label settings.

## Troubleshooting



| Symptom | Cause | Fix |
| --- | --- | --- |
| `could not load '<path>' (error 126)` | A dependency of the runtime DLL is missing — usually `cublas64_13.dll`, `cublasLt64_13.dll`, `cudart64_13.dll` or `vcomp140.dll` for CUDA, or the system Vulkan loader (`vulkan-1.dll`) for the Vulkan variant. | Reinstall the package so `bin\` is complete, or install/repair the GPU driver; run `dumpbin /dependents` on `parakeet.dll` and `pkc_ggml*.dll`. |
| `error 127` in a build from before the rename | Another plugin already loaded a bare `ggml.dll` (obs-localvocal ships one) and Windows resolved imports by base name. | Use the current build: its runtime imports `pkc_ggml*.dll`, so both plugins can be loaded at once. |
| Model list is empty or says the catalogue could not be fetched | The firewall or proxy blocked the Hugging Face API, or the machine is offline. | Allow OBS through the firewall and press **Refresh list**; downloaded models still work through the **Model** path. |
| Download ends with `digest mismatch` | The bytes on disk did not match the published SHA-256 (partial file from an older transfer, or a proxy that rewrites content). | The file is quarantined as `.bad`; delete it and download again. |
| Model loads but no captions | The source is silent, or speech never pauses (segments are cut at 12 s), or the text source is not in the scene. | Check the source's audio meter; look for `worker: in=… rms=…` in the log. |
| Captions appear in the wrong place | The plugin-created text source keeps its default bottom-centre transform. | Move/scale the `Parakeet Captions` source; or select your own text source in the filter properties. |
| Captions are extremely slow, or `Active device` shows CPU | **CPU (slow fallback)** is selected, or the loaded runtime found no usable GPU and fell back to CPU. The CPU path is not fast enough for live captions. | Choose **Auto (first GPU)** or a specific GPU in **Compute device**. If no GPU is listed, check that the installed runtime variant matches the GPU/driver (CUDA 13.5 vs 12.9, or Vulkan) and that the driver is installed; restart OBS if another Parakeet filter is active. |
| The selected device did not change after another Parakeet filter was active | The runtime's compute backend is process-global and is only reset when no Parakeet worker is alive; the setting is saved and applied on the next start. | Restart OBS. |

## OpenSpec

OpenSpec is the spec-driven planning tool used to record behaviour specs and
in-progress changes; `openspec/config.yaml` holds the project constraints that
OpenSpec workflows should follow.

```powershell
openspec list                     # active changes and task progress
openspec view                     # dashboard
openspec validate <change> --strict
```

Capabilities live under `openspec/specs/`: `bundled-runtime`,
`caption-capture`, `caption-display`, `caption-transcription`,
`model-catalog`, `model-manager-dialog`, `settings-panel`, `speaker-labels`,
`speaker-manager-dialog` and `speech-vad`. Completed changes move to
`openspec/changes/archive/`.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md) for requirements, build/runtime/package
steps, OBS smoke testing, CI notes and security reporting.

## License

The plugin source in this repository is licensed under the **GNU General Public
License v2.0** — see [LICENSE](LICENSE). Third-party components bundled in the
runtime and release packages are covered by their own licenses; see
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) and the NVIDIA CUDA EULA texts
under `licenses/`. The model download catalogue keeps each model's upstream
license (summarised under [Models](#models)).

## Layout

```
src/plugin-main.c          module entry point and registered objects
src/caption-filter.c       filter, native properties pane, dialog hooks
src/manager-dialog.cpp     Qt Models and Speakers window
data/locale/               plugin strings
cmake/                     obs-plugintemplate build machinery
openspec/                  specs, changes, task tracking
buildspec.json             pinned OBS and obs-deps versions
CMakePresets.json          windows-x64 configure/build presets
```
