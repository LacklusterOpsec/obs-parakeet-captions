# Proposal

## Why

Live captions still trail speech and occasionally split or misplace words. The
review in `docs/obs-33.1.0-and-performance-review.md` found concrete causes:

- the plugin renders partials only from the runtime's finalized `"words"`
  array, so the word currently being spoken stays hidden until the next word
  starts;
- after an `<EOU>` the runtime leaves the trailing word open and the plugin
  waits out a fixed 1.2 s grace window, which delayed commits by ~1.1–1.2 s and
  let a late trailing word spill into the next line in the contended run;
- the first streaming chunk pays CUDA graph warm-up/projection setup, and audio
  queued during model load/warm-up can leave startup captions trailing live
  audio;
- enabling Speaker labels replaces the fast EOU stream with speaker-attributed
  streaming (~3–5 s attributed-text commit lag), while segmented labels
  re-transcribe a 15 s context window for every 2–6 s segment;
- smaller avoidable costs remain: 10 ms ring polling, synchronous text-source
  updates from the worker, a 6 s default line rollover, and Auto device
  selection that can pick an integrated GPU.

The result should be closer-to-real-time word display and line commits without
changing the "no cloud, in-process" design or breaking existing settings,
scenes, SRT output, or speaker-bank compatibility.

## What Changes

- **Live open-word partials:** Consume the streaming JSON `"text"` delta (or an
  equivalent runtime open-word API) so the in-progress caption shows the word
  currently being decoded, reconciling with finalized `"words"` when they
  arrive.
- **Immediate EOU commit:** Patch the vendored parakeet.cpp streaming session
  to flush the open word on `<EOU>`/`<EOB>` before resetting decoder/encoder
  state, drain it with the EOU event, and commit the line without the fixed
  1.2 s grace wait. Keep a safe fallback for older runtime DLLs that do not
  flush the open word.
- **Stream start-up:** Warm the streaming session after model load and trim
  stale ring audio after load/warm-up to a short recent window (~0.5 s), so
  first captions do not sit behind a cold-start stall or a multi-second
  backlog.
- **Coalesced publishing and event-driven wake:** Replace the worker's 10 ms
  idle polling with a wake-up path that keeps `filter_audio` allocation- and
  lock-free; avoid resolving/updating the OBS text source synchronously on every
  word by caching and/or coalescing updates through a UI-thread queue.
- **Speaker-label latency decoupling:** Keep the cache-aware EOU text path
  active when labels are enabled; resolve diarization/identity asynchronously
  and attach labels without adding a fixed multi-second text-commit delay.
  Segmented labels transcribe only the new segment and avoid re-transcribing a
  15 s ASR window per segment; move speaker embedding off the worker's critical
  audio-feed path. Update the labels-lag warning to describe the actual
  trade-off.
- **Defaults and Auto device:** Lower the default max line length from 6 s to
  3 s for new filters (existing saved values remain unchanged); make Auto prefer
  a discrete GPU over an integrated GPU and warn when only/an iGPU is active.
- **Measurement and guidance:** Run an idle-GPU A/B across the streaming EOU
  quantizations (`q8_0`, `q6_k`, `f16`) and the low-risk runtime build options
  (`GGML_CUDA_COMPRESSION_MODE=speed`, LTO, MMQ/cuBLAS) and update the
  speed/quality heuristic or README guidance only where measurements justify
  it. Document that multiple Parakeet filters each load their own model and can
  contend for one GPU.

## Capabilities

### New Capabilities

None.

### Modified Capabilities

- `caption-transcription`: streaming partials include the open word; EOU
  commit includes the trailing word immediately without a fixed grace wait;
  stream warm-up occurs before live captioning.
- `caption-display`: the in-progress line reflects open-word token deltas
  without waiting for the next word and is updated without blocking the audio
  worker.
- `caption-capture`: startup audio backlog is bounded to recent audio after
  model load/warm-up; the worker wakes on new audio without adding audio-thread
  locks or blocking.
- `speaker-labels`: labels no longer replace the low-latency EOU streaming text
  path; attribution is asynchronous/decoupled, segmented attribution avoids
  per-segment 15 s ASR re-transcription, and speaker embedding does not block
  audio feeding.
- `settings-panel`: default line length for new filters is 3 s; Auto prefers a
  discrete GPU over an iGPU and warns when an iGPU is active.

## Out of Scope

- Linux/macOS support.
- Cloud or out-of-process inference, model bundling, or shipping Qt DLLs.
- Sharing one model session between multiple Parakeet filters (per-filter
  independence stays; duplicate loading/contention is documented).
- VAD algorithm changes (Silero VAD is already negligible cost; VAD latency is
  a separate segmentation trade-off).
- Upgrading OBS Studio, Qt, or the pinned parakeet.cpp commit beyond the small
  streaming patch described here; OBS 33.1.0 compatibility remains governed by
  the separate compatibility review.
- Rebuilding or uploading release packages unless requested separately.

## Impact

- `src/caption-worker.c`, `src/caption-worker.h`, `src/parakeet-api.c`,
  `src/parakeet-api.h`, `src/caption-filter.c`, `src/caption-text.c`,
  `src/caption-text.h`, `data/locale/en-US.ini`.
- Vendored parakeet.cpp streaming session patch and runtime rebuild scripts /
  runtime DLLs; parakeet ABI 11 C API remains unchanged unless an optional
  open-word getter is added with runtime feature detection. All three runtime
  variants (`cuda12.9`, `cuda13.5`, `vulkan`) are affected by the patch and
  must be rebuilt/verified separately.
- Existing OBS settings and scenes remain readable; only the default value for
  `max_segment_seconds` changes for new filters. Existing `speakers.json`
  format, 16-speaker cap, SRT history non-rewrite rules, and DLL rename/collision
  isolation stay unchanged. Existing runtime DLLs without the EOU open-word
  flush continue to work through the fallback path.
- Docs: README, CONTRIBUTING/build notes, performance review, OpenSpec specs.
