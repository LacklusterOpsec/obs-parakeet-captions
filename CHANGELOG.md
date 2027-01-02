# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to
[Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

## [0.4.0] - 2026-12-30

### Added

- Per-variant Windows setup installers built with Inno Setup 6
  (`obs-parakeet-captions-0.4.0-<variant>-setup.exe`), produced by
  `native/build-installer.ps1` / `native/installer.iss`. The installer detects
  the OBS installation, refuses to run while OBS is open, replaces stale runtime
  DLLs when switching variants, and leaves user models, `speakers.json` and
  settings under `%APPDATA%\obs-studio\plugin_config\obs-parakeet-captions\`
  untouched on install and uninstall.
- Live partial captions now include the currently open word, taken from the
  streaming runtime's `"text"` deltas instead of waiting for the next word to
  finalize it; finalized words continue to supply timing and SRT cues.
- An additive `PARAKEET_STREAM_CAP_EOU_FLUSHES_WORD` runtime capability for the
  patched vendored parakeet.cpp streaming session, with a no-split fallback for
  older runtime DLLs.
- Stream warm-up after model load to move one-time graph/cache setup out of the
  first live utterance, plus startup trimming that keeps only the most recent
  ~0.5 s of queued audio after load/warm-up.
- Asynchronous speaker attribution: streaming speaker labels now keep the
  low-latency EOU text stream active while streaming diarization and speaker
  embedding run on a separate per-filter attribution path; segmented labels
  transcribe each finished segment once and reuse the continuous diarization
  stream instead of re-transcribing a 15 s context window per line.
- Event-driven worker wake through a Windows event, and a coalesced UI-thread
  caption publisher that applies the latest rendered caption without blocking
  the worker.
- New-filter **Max line length** defaults to 3 seconds (saved filters keep their
  stored value); **Auto** compute device prefers the first discrete GPU and only
  falls back to an integrated GPU when no discrete GPU is reported, with warning
  text for integrated GPUs alongside the existing CPU warning.
- Host tests for streaming open-word/EOU state (`stream-state`), segment-to-
  utterance speaker attribution (`attrib-map`), and latest-audio ring trimming,
  plus an OBS Studio 33.1.0 compatibility and performance review document.

### Changed

- EOU lines commit immediately with the trailing word included; the fixed 1.2 s
  post-EOU grace wait was removed.
- Speaker Labels warning text now describes compute and attribution latency,
  unlabelled lines when attribution has not resolved at commit time, EOU text
  cadence, and that labels remain optional.
- Existing OBS 33.0.3-bound builds remain binary-compatible with OBS Studio
  33.1.0; the build pin was not changed.

### Fixed

- Late trailing words after an `<EOU>` no longer spill into the next caption
  line; the vendored runtime patch finalizes the open word on `<EOU>`/`<EOB>`
  before resetting streaming caches.
- Startup caption lag from model-load/warm-up audio backlog is avoided by
  stream warm-up and trimming queued audio before the worker starts consuming it.

## [0.3.0] - 2026-12-24

### Added

- Per-filter **Compute device** picker in the **Model** group: `Auto (first GPU)`,
  every GPU reported by the loaded runtime (`CUDA0`, `Vulkan0`, `Vulkan1`, …),
  and `CPU (slow fallback, not for live captions)` last.
- **Active device** row reporting the device the worker actually loaded, with
  `device=…` added to the `worker: model loaded` log line; an open properties
  pane refreshes it automatically when a worker restart finishes.
- Runtime device API in all three packages (`device_api.cpp`): stable C wrappers
  enumerate devices, validate and select a device, report errors, and report the
  active device.
- Clear CPU-fallback warning text/styling in both the hint and the Active device
  row, plus `native/check-device-runtime.ps1` for enumeration, invalid-device
  rejection, and optional multi-device transcription checks.

### Changed

- Device switching resets the process-global backend immediately when no
  Parakeet worker is alive; with another Parakeet filter active, the saved choice
  applies after OBS restarts.
- `native/build-runtime.ps1` now uses a compact child `PATH` so long PowerShell
  profiles no longer overflow `vcvars64.bat`.

## [0.2.0] - 2026-12-20

### Added

- Models tab **Speed / Quality** column with a 0–10 heuristic balance score,
  row/header tooltips, and `n/a` for helper/unknown models; the table opens
  sorted best-first, and numeric Size and Speed / Quality headers are sortable
  while preserving filter and selection.
- Vulkan runtime variant for NVIDIA, AMD, and Intel GPUs with a Vulkan
  1.3-capable driver: ships `pkc_ggml-vulkan.dll`, bundles no CUDA runtime, and
  uses the system `vulkan-1.dll` loader. `PARAKEET_DEVICE` can select a specific
  Vulkan device, with CPU fallback if no Vulkan device is usable.

### Changed

- Updated loader error messages and public documentation for runtime variants,
  model requirements, and third-party notices/OpenSpec records.

## [0.1.0] - 2026-12-16

### Added

- Native Windows x64 OBS Studio 33.0.3 audio filter for local live captions
  through parakeet.cpp, with pass-through audio, no cloud service, and no
  separate worker process.
- Standard OBS text-source caption display: select an existing text source or
  auto-create and attach one to the current scene, with configurable
  `caption_lines` (1–5) and `max_segment_seconds` (2–30).
- Lock-free mono audio tap ring buffer (4 s at 48 kHz) downmixing non-NULL
  planes; the worker resamples 48 kHz to 16 kHz and keeps `filter_audio`
  allocation- and lock-free.
- In-process parakeet.cpp runtime loading (ABI 11) with streaming EOU captions:
  partial lines while speaking, utterance-end commits, a maximum-utterance cut
  for nonstop speech, and word timestamps.
- SRT export written from committed caption lines and word timestamps, with a
  configurable offset and speaker labels carried into cues.
- Self-contained vendored runtime built as its own CMake project from a pinned
  parakeet.cpp commit, with `ggml` DLLs renamed `pkc_ggml*` to coexist with
  other plugins such as obs-localvocal and loaded from the plugin data directory
  by default.
- Separate CUDA 13.5 and CUDA 12.9 runtime packages with portable fatbin
  architectures, per-variant packages (not mergeable because each supplies its
  own backend and runtime major-version dependencies), bundled CUDA runtime
  libraries, and no bundled Qt DLLs.
- In-app model catalogue backed by the Hugging Face tree API, per-family
  licence display, local model-state tracking (absent/partial/present/mismatch),
  SHA-256 verification with mismatch quarantine as `.bad`, and a Range-resumable
  WinHTTP downloader with progress and cancellation that never overwrites an
  existing `.gguf`; local `.gguf` models remain listable offline.
- **Models and Speakers** Qt dialog owned by OBS's main window: a filterable
  Models tab with live download progress, Cancel/Resume and Use selected model,
  plus a Speakers tab with inline rename and merge. All dialog strings are
  localized through `obs_module_text`.
- Opt-in model-driven VAD segmentation using a standalone Silero/VAD GGUF or
  the ASR bundle's `vad` component, with a 30 s rolling audio window,
  timestamp-based slicing, short-region dropping, long-turn cutting, and
  fallback to the energy gate when VAD is unavailable.
- Speaker labels for streaming and segmented models, with single-voice
  suppression, `Speaker N` numbering, and voice-based identity using the
  speaker encoder: per-utterance embeddings matched against a persisted
  `speakers.json` bank (16-speaker cap, encoder-family/identity tagging,
  rename and merge), without rewriting captions or SRT cues already written.
- Grouped native properties pane (**Model**, **Captioning**, **Speaker
  labels**, **Subtitles**, **Model manager**, **Status**) with labelled status
  rows, explicit severity, optional-path hints, conditional label controls,
  model summary, and the **Open model manager…** button.
- Bundle component selection (`auto`/`asr`), liveness reporting for dropped
  frames and idle audio, status/error reporting, and actionable loader errors
  for missing runtime DLLs or base-name collisions.
- Host-test targets and helper scripts for audio ring behavior, API loading and
  error mapping, SHA-256, model store, attribution parsing, speaker mapping,
  stream behavior, attribution checks, downloads, speaker checks, and packaging;
  minimal Windows CI plus a manual self-hosted Runtime Compatibility workflow;
  third-party notices and bundled license texts.

### Changed

- EOU commits wait up to a 1.2 s grace window for a trailing word instead of
  waiting for a word from the next utterance; restarted workers discard stale
  queued audio and run at above-normal priority, and the ring drop counter is
  atomic for host-side discard tests.

[Unreleased]: https://github.com/LacklusterOpsec/obs-parakeet-captions/compare/v0.4.0...HEAD
[0.4.0]: https://github.com/LacklusterOpsec/obs-parakeet-captions/compare/v0.3.0...v0.4.0
[0.3.0]: https://github.com/LacklusterOpsec/obs-parakeet-captions/compare/v0.2.0...v0.3.0
[0.2.0]: https://github.com/LacklusterOpsec/obs-parakeet-captions/compare/v0.1.0...v0.2.0
[0.1.0]: https://github.com/LacklusterOpsec/obs-parakeet-captions/releases/tag/v0.1.0
