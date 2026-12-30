# Design

## Context

See `proposal.md` for motivation and the specs under
`specs/` for the behavior contract. The current implementation uses one
worker thread per filter (`src/caption-worker.c`) that drains a lock-free ring
filled by `filter_audio()`, resamples to 16 kHz, and feeds either the cache-aware
EOU stream, a speaker-attributed stream (`sas_stream_*`), or segmented ASR.
Models are loaded through the dynamic `parakeet.dll` C API (ABI 11), and one
process-global parakeet backend serializes graph computation.

The plugin remains Windows x64-only, uses OBS Studio 33.0.3 headers and Qt
6.11.1 (obs-deps 2026-10-23), and keeps parakeet.cpp's `pkc_ggml*.dll` names
and separate `cuda12.9`/`cuda13.5`/`vulkan` runtime packages. `filter_audio`
must stay allocation- and lock-free and pass audio through unchanged.

## Goals / Non-Goals

**Goals:**

- Show the currently open streaming word without waiting for word finalization.
- Commit EOU lines immediately with the trailing word included and no fixed
  1.2 s grace delay.
- Hide cold-start warm-up and bound stale startup audio so captions start close
  to live.
- Keep the EOU text path fast when speaker labels are enabled; make attribution
  asynchronous and stop re-transcribing a 15 s context for every segmented line.
- Remove avoidable wake/publish latency, lower new-filter line rollover to 3 s,
  and prefer a discrete GPU in Auto.
- Validate model/runtime tuning options on an idle GPU and keep documented
  guidance honest.

**Non-Goals:**

- Changing the pinned parakeet.cpp commit beyond a small, local streaming
  patch; keeping C ABI 11 compatible for older runtime DLLs.
- Making two Parakeet filters share one model/context. Per-filter independence
  remains; duplicate model loading/GPU contention is documented.
- Changing VAD behavior or the Silero VAD model (VAD is not the bottleneck).
- Linux/macOS support, cloud/out-of-process inference, model bundling, Qt DLL
  packaging, or release asset regeneration (unless separately requested).
- Guaranteeing a label for every line; unresolved attribution may commit an
  unlabelled line rather than delaying text.

## Decisions

### 1. Open-word partials from the existing streaming JSON

`stream_feed_json` already returns both `words` (finalized words) and `text`
(the new token text since the previous call, including the open word). The
worker will parse the `text` delta and maintain the current utterance's live
text; finalized `words` remain the source of timestamps, commit boundaries and
SRT cues.

- Display the accumulated utterance text below committed lines while it is
  open; when an utterance commits, clear that buffer so the committed line is
  not duplicated.
- Reconcile the open-word text with finalized words using word timestamps and
  ordering; no second text path is created.
- Keep a bounded feed so one JSON document corresponds to at most the chunks
  that were actually ready; when catching up after a backlog, feed in chunks
  small enough that EOU events can be associated with their text/words.
- Alternative considered: add an ABI-breaking C API for the open word. The
  existing JSON already carries the needed text and is available in ABI 11; no
  breaking runtime API change is needed. If a later runtime adds an open-word
  getter, it can be feature-detected without changing this display contract.

### 2. Runtime EOU word flush and capability detection

In vendored parakeet.cpp's `StreamingSession`, an `<EOU>`/`<EOB>` currently
resets the decoder/encoder state while `regroup_words(flush_all=false)` leaves
the final word open. Patch the streaming session so, when an EOU/EOB chunk is
processed, the open word is finalized (`regroup_words(/*flush_all=*/true)`)
before caches are reset. The finalized word is then drained with the EOU event
in the same JSON response.

Add an additive capability flag to the runtime's existing stream-caps query
(for example a new bit alongside `PARAKEET_STREAM_CAP_EOU_EVENTS`) so the plugin
can detect a runtime that flushes the word on EOU. The C ABI stays 11.

- With a flushing runtime, `streaming_commit()` commits immediately when the
  EOU event arrives; no grace timer is needed.
- With an older runtime lacking the flag, the plugin keeps the last word as
  pending instead of committing it into the next line: when the delayed word
  is finalized (at the next word or finalize), the previous line is committed
  first, then the next line begins. The fixed 1.2 s deadline that caused the
  observed split is removed.
- All three runtime variants must be rebuilt with the patch and verified;
  an old runtime DLL still loads through feature detection.

### 3. Stream warm-up and startup ring trim

After opening a cache-aware stream (or buffered stream), the worker runs a
short synthetic warm-up on the worker thread before reporting ready:
feed silence/low-level synthetic audio for enough encoder chunks to exercise
one-time graph/cache setup, then call `parakeet_capi_stream_reset()` (bind
`stream_reset` with feature detection; if missing, recreate the stream) so the
warm-up audio is not part of the transcript. Warm-up is best-effort: failure is
logged and captioning continues.

The ring currently rounds `48000 * 4` up to 262,144 frames (~5.5 s). Add a
worker-only `pc_ring_keep_latest(ring, keep_frames)` that atomically advances
`read_index` to retain only the newest ~0.5 s of audio. Call it after model
load/warm-up and before processing live audio. It never runs in `filter_audio`;
the audio callback still only downmixes and writes. Trade-off: words spoken
during a long load/warm-up are intentionally dropped in favour of live
alignment.

### 4. Event-driven wake and coalesced caption publishing

- Add a wakeable wait to the worker loop instead of `Sleep(10)` polling. The
  audio callback may signal a Windows event with `SetEvent` after a successful
  ring write; `SetEvent` is non-blocking and allocation-free, so `filter_audio`
  remains OBS-thread safe. The worker waits on the event with a bounded timeout
  as a safety net. Host tests will cover ring behavior without requiring an
  event, and the worker owns the event lifetime (closed after thread join).
- Replace synchronous per-word `obs_get_source_by_name` / `obs_source_update`
  calls on the worker thread with a small publisher that keeps the latest full
  caption text in a lock-protected or atomically swapped slot and dispatches at
  most one coalesced UI-thread update (for example via `obs_queue_task` with an
  owning/refcounted state). Committed lines are never dropped; intermediate
  partials may be replaced by a newer complete state. The audio callback never
  touches this state.

### 5. Speaker-label attribution worker

Keep the main worker's current EOU stream as the only text path. Add a
separate attribution path (per-filter worker thread or equivalent existing
worker-owned queue) that receives a copy of the resampled 16 kHz PCM and uses
the runtime's streaming diarization C API (`parakeet_capi_diarize_stream_*`)
with the selected latency mode, plus the existing speaker-bank matching and
`parakeet_capi_speaker_embed_pcm` for identity.

- The main worker remains responsible for words, line commit timing, text
  output and SRT; it never calls the SAS stream API for labels.
- Diarization produces time-stamped speaker segments. At a commit boundary the
  main worker looks up whether a segment covering the utterance is already
  resolved. If yes, it maps the speaker index through the bank/identity and
  prefixes the line; if not, it commits the line unlabelled on time. Later
  lines use the resolved identity; existing caption/SRT text is never rewritten.
- Segmented labels: transcribe the finished segment once with the ASR path and
  attribute it from the continuous streaming diarization result. The 15 s
  `transcribe_and_diarize_json()` call is removed from the per-segment path.
- Speaker embedding runs on the attribution path, not the main audio-feed/commit
  loop. The speaker bank keeps its existing `bank_lock`, 16-speaker cap,
  encoder-tagged persistence and rename/merge semantics.
- The parakeet runtime's backend is process-global and serialized, so both
  workers share one compute backend. The main EOU worker gets priority; the
  attribution worker runs diarization/embedding opportunistically in small
  slices when the main worker is waiting for audio or otherwise idle. If the
  runtime lacks the streaming diarization exports, feature-detect and fall back
  to the existing SAS/segmented attribution behavior rather than failing.
- Default latency mode remains `very low` (0.64 s) unless measurements show a
  better default; the UI warning is updated to explain that text keeps EOU
  cadence, attribution may lag/leave a line unlabelled, and labels add compute.

### 6. Defaults and Auto GPU preference

- Change `filter_defaults()` `max_segment_seconds` default from 6 to 3. OBS
  only calls defaults for keys not present in saved settings, so existing
  filters keep their saved value; document the change for new filters.
- When the saved device is empty (Auto), enumerate runtime devices through
  `pc_pk_devices()`, choose the first device with type `gpu` (discrete), and
  use the first `igpu` only if no discrete GPU is reported. Pass the chosen
  name to `pc_pk_open_device()` while keeping the saved `device` setting empty.
  Detect iGPU selection for the hint/Active device warning (warning colour,
  suggesting a discrete GPU for live captions); keep CPU warning behavior,
  explicit device choices, unknown saved values and the deferred-switch rules
  unchanged. Older runtimes without device enumeration fall back to the old
  empty-device Auto path.

### 7. Measurement and compatibility work

Run an idle-GPU benchmark of `realtime_eou_120m-v1` `q8_0`, `q6_k`, and `f16`
using a committed or documented harness, plus small A/B runs of runtime build
options (`GGML_CUDA_COMPRESSION_MODE=speed`, `GGML_LTO`, MMQ/cuBLAS) and record
results in the performance review. Only change `model-store.c` heuristic values
or README guidance if measurements justify it; no runtime flag changes are
made permanently without a measured win and portability check. Document that
multiple filters each load their own model and contend on one GPU; no model
sharing is introduced in this change.

## Risks / Trade-offs

- **Open-word text vs finalized words** → keep one utterance text buffer and
  clear it on commit; test duplicate/late-word cases and multi-chunk feeds so
  text never duplicates or drops.
- **Older runtime DLLs** → feature-detect stream reset and EOU-flush capability
  (new optional cap bit); keep the old-runtime path free of the splitting grace
  deadline and fall back to current label behavior if streaming diarization
  exports are absent.
- **Runtime patch changes three variants** → rebuild and verify `cuda12.9`,
  `cuda13.5`, `vulkan`; keep ABI 11 and package variants separately; ship no Qt
  DLLs.
- **Shared backend contention with attribution** → run attribution
  opportunistically only when the EOU worker is not behind; accept that some
  lines commit unlabelled; measure idle-GPU performance before/after.
- **Dropping startup audio** → bounded ~0.5 s trim makes captions live-aligned
  after load/warm-up but can miss words spoken during startup; document the
  trade-off.
- **Event signalling in audio callback** → only optional non-blocking `SetEvent`
  after ring write; preserve allocation-free/lock-free pass-through and test the
  ring independently.
- **Publisher lifetime/threading** → use refcounted/owned state and stop/join
  cleanup so queued UI updates cannot touch a destroyed filter or source.
- **iGPU warning false positives** → rely on runtime device types (`gpu` vs
  `igpu`); if enumeration is unavailable, leave Auto unchanged without a
  warning.

## Migration Plan

- No scene/settings migration is required for existing filters; only new
  filters pick the 3 s line-length default. `speakers.json`, saved scene
  filters, SRT format/history, and device settings stay compatible.
- Older runtime DLLs and older `parakeet.dll` builds fall back gracefully via
  feature detection; rebuild all three bundled runtime variants with the EOU
  flush patch before releasing.
- Rollback is a normal revert of plugin plus runtime patch/DLLs; no stored data
  format changes.

## Open Questions

None blocking planning. Exact idle-GPU benchmark numbers and whether any
quantization heuristic changes are justified will be answered by the
measurement tasks during implementation.
