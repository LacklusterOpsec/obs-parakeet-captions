# OBS 33.1.0 compatibility and real-time performance review

Review date: 2026-12-30.

This note records the OBS Studio 33.1.0 upgrade assessment and the follow-up
latency/performance investigation for `obs-parakeet-captions`. It is an
engineering review, not a release announcement.

## 1. OBS Studio 33.1.0 compatibility

### Bottom line

The existing v0.3.0 release build (built against OBS Studio 33.0.3) is
binary-compatible with OBS Studio 33.1.0 and loads and runs without a rebuild or
source changes. This was confirmed by API, export, and binary inspection and by
a live smoke test of the updated build on the official OBS Studio 33.1.0 Windows
x64 zip extracted to a temporary test install (the installed OBS was left
untouched).

### Evidence

- Public plugin-facing headers are unchanged between 33.0.3 and 33.1.0:
  `obs.h`, `obs-module.h`, `obs-source.h`, `obs-frontend-api.h`, and the audio
  headers used by the plugin. Only `obs-config.h` version macros change;
  internal `libobs/obs-output.h` gains a `raw_audio_monitoring` callback that
  this plugin does not use.
- Release DLL exports are identical:
  - `obs.dll`: 1,781 exports in both, zero added/removed.
  - `obs-frontend-api.dll`: 100 exports in both, zero added/removed.
  - Every symbol imported by the current plugin resolves against the 33.1.0
    release DLLs: 67 from `obs.dll`, 2 from `obs-frontend-api.dll`, 80 from
    `Qt6Core`, and 345 from `Qt6Widgets`.
- Dependencies and Qt ABI are unchanged on Windows x64:
  - OBS 33.1.0 is built with the same `obs-deps 2026-10-23` dependency set.
  - Qt remains 6.11.1; `Qt6Core.dll`, `Qt6Gui.dll`, and `Qt6Widgets.dll` in the
    33.1.0 Windows zip are byte-identical to the 33.0.3 versions.
- The module version gate accepts older minor versions. A plugin built against
  33.0.3 reports `LIBOBS_API_VER` 33.0.3, which is accepted by 33.1.0.
- OBS 33.1.0's new restricted-plugin version check only affects five named
  third-party plugins (`aitum-multistream`, `aitum-stream-suite`,
  `obs-streamelements-core`, `sl-browser-plugin`, `vertical-canvas`).
  `obs-parakeet-captions` is not restricted and does not need a manifest for
  this check.
- Behavioral changes reviewed:
  - Properties refresh now closes a child `QDialog` of the properties view. The
    Models and Speakers dialog is parented to OBS's main window, so this does
    not affect it.
  - New ASIO/VST3 features and Windows audio-monitoring mix code do not alter
    the audio-filter callback or text-source APIs used by this plugin.
  - GDI+ text source creation and properties APIs used by the plugin are
    unchanged.

### If the build pin is bumped to 33.1.0

No plugin `src/` changes are expected. Required and recommended updates:

1. `buildspec.json`
   - `dependencies.obs-studio.version`: `33.0.3` -> `33.1.0`.
   - `dependencies.obs-studio.hashes.windows-x64`: replace with the SHA-256 of
     `https://github.com/obsproject/obs-studio/archive/refs/tags/33.1.0.zip`:
     `DEBDCA20D4165A09F08E5126F193B825012B989225A36B06332D1BB1ADA55A19`.
   - `prebuilt` stays at `2026-10-23` with the same hash.
   - The plugin `buildspec.json` `qt6` entry currently still says `2025-07-11`
     and is unused on Windows (Qt comes from OBS's own buildspec/preset). It can
     be left alone unless macOS build metadata is being maintained.
2. `CMakePresets.json`
   - Update the `windows-x64` `Qt6_DIR` cache variable from
     `.deps/obs-studio-33.0.3/.deps/obs-deps-qt6-2026-10-23-x64/lib/cmake/Qt6`
     to
     `.deps/obs-studio-33.1.0/.deps/obs-deps-qt6-2026-10-23-x64/lib/cmake/Qt6`.
     This is required for fresh configure and CI, where the old source tree does
     not exist.
3. Configure cleanly. The existing `build_x64` cache and `.deps` paths point at
   the 33.0.3 dependency tree; remove the build cache or use a clean build
   directory so CMake fetches and builds OBS 33.1.0 once and picks up the new
   headers/libraries. Then rebuild the plugin and run `check-api` and
   `check-audio`.
4. Update version references in `README.md`, `CONTRIBUTING.md`,
   `openspec/config.yaml`, and the local-only `AGENTS.md` (pinned dependencies
   and docs-mcp notes). Optionally scrape/index `obs-studio` 33.1.0 in
   docs-mcp-server. CI workflows do not hardcode the OBS version and need no
   edits.
5. If publishing new packages, rebuild the plugin DLL and run
   `native/package.ps1`; the CUDA/Vulkan runtime DLLs are independent of the
   OBS version. Consider a plugin version bump (`0.3.0` -> `0.3.1`) for a new
   release.

### Compatibility trade-off

The module version gate is one-way: a plugin compiled against 33.1.0 reports
`LIBOBS_API_VER` 33.1.0 and is rejected by OBS 33.0.x as "compiled with newer
libobs". Therefore:

- To keep supporting OBS 33.0.3 and 33.1.0 with one binary, keep the build pin at
  33.0.3; that binary is accepted by both. Add 33.1.0 to "tested on" after a
  smoke test.
- To make 33.1.0 the minimum, bump the pin as above and update the documented
  requirement; 33.0.x users will need the older build.

## 2. Real-time / faster processing optimization review

### Method and benchmark caveat

The review combined source inspection of the plugin and the pinned parakeet.cpp
runtime (`01abde80dd018570f7590bf59fcb46a495e8c0c2`, ABI 11) with a small
temporary `ctypes` harness that called the runtime C API directly on the local
CUDA backend. At review time the pinned parakeet.cpp commit matched upstream
`HEAD`, so there was no newer upstream commit to pull for free speedups.

The initial timing run happened while OBS was running on the same machine, so
those wall-clock latencies, throughput numbers, and catch-up stats are
**contended and indicative only**. Structural observations — JSON field
ordering, word finalization rules, EOU behavior, and code paths — are independent
of timing contention and were confirmed in the runtime source. A separate clean
idle-GPU run (OBS closed) is recorded below.

### Implementation status (2026-12-30)

All actionable items from the review were implemented in the
`optimize-realtime-performance` OpenSpec change:

- Open-word partials now come from streaming `"text"` deltas (`stream-state.c`);
  finalized `"words"` provide timing/SRT.
- The vendored parakeet.cpp streaming patch finalizes the open word on
  `<EOU>`/`<EOB>` and reports the additive
  `PARAKEET_STREAM_CAP_EOU_FLUSHES_WORD` capability; the plugin removes the
  fixed 1.2 s grace and keeps an old-runtime no-split fallback.
- Stream warm-up runs after model load; startup audio is trimmed to the most
  recent ~0.5 s; the worker wakes on a Windows event instead of polling; caption
  publishing is coalesced onto the UI thread.
- Speaker labels keep the EOU text stream active and resolve diarization /
  embedding asynchronously on a separate attribution path; segmented labels
  transcribe each segment once and reuse continuous diarization. Older runtimes
  without streaming diarization keep the legacy SAS/combined fallback.
- New-filter `max_segment_seconds` default is 3 s; Auto prefers discrete GPUs and
  warns on integrated GPUs.
- Runtime DLLs for `cuda12.9`, `cuda13.5`, and `vulkan` were rebuilt and
  architecture/device checks passed. Host tests (`check-api`, `check-audio`,
  `check-sha256`, `check-model-store`) pass.
- VAD code was not changed; multiple Parakeet filters still load separate model
  copies and contend for one GPU backend (documented in the README).
- OBS Studio 33.1.0 live smoke testing passed on a temporary test install
  (extracted official zip; installed OBS untouched). Verified: plugin load;
  properties groups/default 3 s Max line length; CUDA `Auto -> CUDA0` and
  Vulkan `Auto -> Vulkan0` discrete selection; CPU and integrated-GPU warning
  states with device-switch worker restart; immediate EOU commits including the
  trailing words (`gospel`, `portrait`, `matter`) in the same line; stream
  warm-up/startup backlog trim; async streaming labels with fresh two-voice
  enrollment and saved bank; segmented labels with bundle VAD/diar/voice; and the
  Models and Speakers dialog. Scenes, profile, `global.ini`, and
  `speakers.json` were backed up and restored after the test.

### Priority 1: Show the currently open word in the live partial

`parse_words()` in `src/caption-worker.c` only consumes the streaming JSON
`"words"` array; `streaming_publish()` builds the partial caption from those
finalized words. The runtime's `StreamingSession` intentionally keeps the last
word open (`regroup_stream_words(..., flush_all=false)`) until the next word
starts or `finalize()` is called. As a result:

- The visible partial caption omits the word currently being spoken until the
  *following* word begins.
- The runtime's JSON `"text"` field already carries token deltas as they arrive
  (`"portra"` then `"it"`, etc.) hundreds of milliseconds to seconds before the
  corresponding entry appears in `"words"`. The plugin ignores `"text"`.
- In the contended run, fragments of `"portrait"` and `"gospel"` appeared in
  `"text"` roughly 1.5–1.9 s before those words were delivered in `"words"`.

**Strategy:** Consume the JSON `"text"` delta for the active partial (or add a
runtime C-API open-word getter), then reconcile it with finalized `"words"`
when they arrive so words are not duplicated. This is likely the largest
visible word-to-caption latency improvement.

### Priority 2: Finalize the trailing word on `<EOU>` and remove the fixed 1.2 s grace

After `<EOU>`, the runtime leaves the trailing word open until the next
utterance begins or the stream is finalized. The plugin compensates with
`STREAM_EOU_GRACE_SECONDS` = 1.2 s in `streaming_commit()`:

- Observed in the plugin commit simulation: lines waited about 1.07–1.20 s
  after the EOU boundary before committing.
- In one turn the grace expired about 20 ms before the trailing word arrived.
  The line committed without `"portrait"`, and `"portrait"` then became part of
  the next line (`"portrait nor is ..."`). This also conflicts with the
  `caption-transcription` spec requirement that trailing words at/before the
  boundary must not be split away.

**Strategy:** Patch the vendored parakeet.cpp streaming session so an
`<EOU>`/`<EOB>` flushes the open word (`regroup_words(flush_all = true)`) before
resetting the encoder/decoder state. Then drain that word with the EOU event
and commit the line immediately without waiting for the grace window. Keep a
compatibility fallback for older runtime DLLs if needed. This should cut
committed-line latency from ~1.1–1.2 s to roughly the model's EOU arrival delay
and fix the split-line bug.

### Priority 3: Pre-warm the stream after model load

The first decoded streaming chunk incurs one-time CUDA graph capture/warmup and
positional-projection setup. Runtime logs show many `CUDA graph warmup complete`
messages during initial graph shapes; the contended run showed a first-chunk
spike up to roughly 0.2 s (the magnitude is inflated by OBS contention).

**Strategy:** After opening the stream, run a short synthetic warm-up (for
example ~1 s of silence/noise, or a short warm-up clip) and reset the stream
before marking the worker "listening"; or warm a temporary stream at startup.
This moves graph capture/one-time setup out of the first real speech. CUDA
graphs were verified to matter on a persistent stream: with graphs enabled and a
warmed graph cache, `q8_0` steady compute is ~0.36 s for the 7.43 s clip (~20.7x
real time), whereas `GGML_CUDA_DISABLE_GRAPHS=1` raises it to ~0.72 s (~2x
slower). Graphs therefore stay enabled and the plugin keeps one persistent
stream across turns; the first passes fill the graph cache during warm-up or the
first utterance.

### Priority 4: Drop stale audio buffered during load/warm-up

`pc_worker_start()` discards the ring once before model load, then
intentionally keeps audio arriving during load. The ring capacity is
`TAP_CAPACITY_FRAMES` rounded up to a power of two: 262,144 frames at 48 kHz,
about 5.5 s.

At the measured ~7–10x realtime rates, draining a full backlog costs roughly
0.5–0.7 s, so initial captions can trail live audio even after startup.

**Strategy:** After load/warm-up completes, keep only the most recent ~0.3–0.6 s
of audio (one or two streaming chunks) and discard older queued audio. Tradeoff:
words spoken during startup are lost, but captions realign with live audio
immediately.

### Priority 5: Decouple speaker labels from the low-latency streaming path

Enabling speaker labels has the largest performance impact:

- With a streaming model, the plugin closes the EOU stream and switches to
  `parakeet_capi_sas_stream_begin_latency()` (`sas_mode`). parakeet.cpp
  documentation states speaker-attributed streaming commits text with about
  **3–5 s of lag** regardless of diarization latency, because it needs at least
  4 s of uncommitted audio plus a 1 s right context.
- With a segmented model plus labels, `transcribe_segment()` calls
  `parakeet_capi_transcribe_and_diarize_json()` over the last
  `DIA_CONTEXT_SECONDS` = 15 s window for every 2–6 s segment. That re-runs ASR
  and diarization over overlapping context for each segment, even though
  `covered_until` suppresses duplicate output.

**Strategies:**

- Keep EOU streaming for captions and run diarization/identity separately and
  asynchronously, attaching labels when they resolve instead of blocking text.
- For segmented labels, stop feeding a full 15 s window to combined ASR +
  diarization every segment; use incremental/streaming diarization, a smaller
  context window where quality allows, or reuse the diarized result across
  overlapping segments.
- Move `pc_pk_speaker_embed()` off the worker's critical path (background
  embedding/queue) so enrollment does not delay the next audio feed.
- If keeping SAS, note the latency modes: model 21.12 s, low 1.04 s, very low
  0.64 s, ultra low 0.32 s input latency, with higher CPU cost for lower modes;
  the 3–5 s text commit lag remains the dominant issue.

**Implemented:** the EOU text path remains active with labels enabled; a
per-filter attribution path receives resampled 16 kHz PCM and runs streaming
diarization plus async speaker embedding behind a priority gate so the EOU
worker is not blocked. Lines commit unlabelled if attribution has not resolved
yet; resolved labels apply to later lines and existing caption/SRT history is
never rewritten. Segmented labels transcribe only the new segment and look up
speaker segments from the continuous diarization stream. The filter pane now
warns that labels add compute and attribution latency while streaming text keeps
EOU cadence. Older runtime DLLs without streaming-diarization exports fall back
to the legacy SAS/combined path.

### Priority 6: Smaller pipeline and CPU wins

- **Event-driven ring wake:** The worker polls the ring with `Sleep(10)` when
  empty. Replace with an event/condition wait (keeping `filter_audio`
  allocation-free, lock-free, and non-blocking) to save up to roughly 10–15 ms
  of wake jitter. Small compared to model chunk cadence but straightforward.
- **Cheaper/coalesced text-source publishing:** `publish()` resolves the text
  source by name and calls `obs_source_update()` via `pc_text_set()` from the
  worker thread on every change. Cache the source reference or hand updates to
  a coalescing UI queue so OBS text rendering cannot stall audio processing,
  especially once open-word partials increase update frequency.
- **Line rollover default (implemented):** Default `max_segment_seconds` is now
  3 s for new filters; existing saved values keep their saved value.
- **Auto compute-device selection (implemented):** Auto resolves to the first
  discrete `gpu` from `pc_pk_devices()`, falling back to an `igpu` only when no
  discrete GPU exists, and the hint/Active device rows warn when an iGPU is
  selected or active. Older runtimes without device enumeration keep the old
  Auto behavior.
- **Multiple filters (documented):** Each Parakeet filter loads its own model
  copy and worker; multiple filters duplicate VRAM use and contend for one
  process-global backend. The README documents using one live caption filter as
  the fast path; sharing a model across filters remains out of scope.
- **VAD is not the bottleneck:** Silero VAD is lightweight (parakeet.cpp notes
  roughly 40 microseconds per 32 ms chunk on one CPU thread). VAD-driven
  segmentation adds detection latency by design; the streaming EOU path avoids
  it. Do not optimize VAD before the streaming/label findings above.

### Priority 7: Model and runtime build experiments

- **Model choice:** `realtime_eou_120m-v1-q8_0` is the lowest-latency streaming
  option and should remain the live default recommendation. `tdt_ctc-110m`
  models are fast offline but segmented (delay includes 400 ms trailing silence
  and line length); 0.6B/1.1B models are slower. The unified buffered model
  (`nemotron-labs-unified-asr-0.6b`) has a 1.12 s default window and re-encodes
  the whole window each step; shorter presets exist via
  `parakeet_capi_stream_begin_opts()` but are not currently bound by the plugin.
- **Quantization A/B (clean idle run, fresh stream per pass):** With OBS closed,
  each model in a fresh process on the RTX 5060 Ti using `speech.wav` (7.43 s,
  1,600-sample blocks):
  - `realtime_eou_120m-v1-q8_0`: load ~0.16 s, compute ~0.83 s (~9.0x real time),
    first-call warm-up max ~164 ms, steady feed p50 ~13.8 ms;
  - `realtime_eou_120m-v1-q6_k`: load ~0.14 s, compute ~0.89 s (~8.4x), max
    ~162 ms, p50 ~15.2 ms;
  - `realtime_eou_120m-v1-f16`: load ~0.18 s, compute ~0.86 s (~8.7x), max
    ~182 ms, p50 ~14.2 ms.
  These fresh-stream figures include graph/setup cost per pass. The quantizations
  are within a few percent once cold-start warm-up is included, so the heuristic
  (`q8_0` baseline, `q6_k` slightly slower/less accurate) was left unchanged and
  `q8_0` remains the live default recommendation.
- **Runtime build flags (A/B rebuilds completed):** Builds use `RelWithDebInfo`
  (`/O2`), Ninja, CUDA graphs, FlashAttention, `GGML_NATIVE`, and
  `GGML_LLAMAFILE`. Five `cuda13.5` runtime variants were built for the local
  `sm_120a` GPU from the same patched source: baseline defaults,
  `GGML_CUDA_COMPRESSION_MODE=speed`, `GGML_LTO=ON`,
  `GGML_CUDA_FORCE_MMQ=ON`, and `GGML_CUDA_FORCE_CUBLAS=ON`. Each was benchmarked
  in fresh processes after warm-up using one persistent streaming session
  (`speech.wav`, 7.43 s, 1,024-sample feeds matching the plugin; three fresh
  processes x ten passes per model). All variants produced the same transcript.
  Median steady compute time for `q8_0` / `q6_k` / `f16`:
  - baseline defaults: `0.362` / `0.363` / `0.359` s (~20.7x real time on `q8_0`);
  - `GGML_CUDA_COMPRESSION_MODE=speed`: `0.367` / `0.364` / `0.359` s
    (+1.5% / +0.9% / -1.2% paired); `pkc_ggml-cuda.dll` grew from 45.5 MB to
    197.2 MB (staged runtime 536.7 -> 688.4 MB) for no steady-state gain;
  - `GGML_LTO=ON`: `0.363` / `0.369` / `0.366` s (+2.0% / +0.5% / +0.9%);
    host DLLs shrink by ~0.7 MB total but there is no speed win;
  - `GGML_CUDA_FORCE_MMQ=ON`: `0.360` / `0.365` / `0.366` s
    (-0.1% / +0.5% / -0.2%);
  - `GGML_CUDA_FORCE_CUBLAS=ON`: `0.361` / `0.353` / `0.364` s
    (+0.6% / -1.7% / +0.8%).
  All performance differences were within the roughly 2% run-to-run noise floor
  (`CUBLAS` helped `q6_k` slightly but was neutral or slower on the other
  quantizations), so no build flag was adopted; `native/runtime/CMakeLists.txt`
  and `native/build-runtime.ps1` keep the defaults. Disabling CUDA graphs via
  `GGML_CUDA_DISABLE_GRAPHS=1` raised warmed steady compute to ~0.72 s on
  `q8_0`, confirming graphs should stay enabled.
  `GGML_CUDA_FA_ALL_QUANTS` is unlikely to help because FlashAttention runs on
  f16/f32 activations unless quantized KV cache is used.
- **Offline models:** parakeet.cpp has an `AsrCommitter` helper for
  streaming-over-offline transcription, but it is not exposed through the C API
  the plugin binds. Adding a C-API wrapper would give non-streaming models
  rolling captions, though the 4 s minimum window + 1 s right context is still
  higher latency than the dedicated EOU model.

### Contended run observations (do not quote as clean benchmarks)

Using `realtime_eou_120m-v1-q8_0` on a 7.43 s clip, feeding 1,600-sample blocks
as fast as possible:

- Model load ~0.26 s; total compute ~1.03 s including the first-chunk warm-up
  spike (max call ~262 ms); subsequent calls around 15–20 ms.
- The real-time-paced 23.6 s two-speaker clip made 1,108 feeds with a median
  feed cost near 0.07 ms and p95 ~28 ms (contended), max ~159 ms; the simulated
  worker fell behind the audio clock by ~1.28 s over the clip because OBS was
  competing for the machine. Treat all timing figures as indicative only.
- Structural outputs from that run: EOU events at ~6.24 s, ~14.08 s, and
  ~19.52 s; plugin-style commit delays ~1.07 s, ~1.20 s, and ~1.07 s. The
  trailing `"portrait"` word was missed by the 1.2 s grace by ~20 ms and landed
  at the start of the next line.

## Implementation outcome

Items 1–4 are implemented and verified by host tests and clean direct-runtime
tests (see implementation status above). Item 5 was measured on an idle GPU:
quantization A/B, CUDA-graph runtime A/B, and full build-flag A/B rebuilds
(compression mode, LTO, forced MMQ, forced cuBLAS) were completed. No
quantization heuristic or runtime build flag was changed because the measured
differences were within noise or came with large binary-size costs. The OBS
Studio 33.1.0 UI smoke pass also completed on a temporary test install, with the
backed-up scenes, profile, and speaker bank restored afterwards. Run `openspec`
verification/archive before committing.
