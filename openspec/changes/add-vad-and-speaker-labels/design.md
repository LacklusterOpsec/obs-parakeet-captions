# Design

## Context

See `proposal.md` for motivation. Constraints from the current implementation:

- Segmented mode cuts on a 20 ms RMS gate (`caption-worker.c`), 6 s default.
- Streaming mode uses the cache-aware EOU stream and needs no VAD.
- parakeet.cpp provides the pieces (ABI 11):
  - `parakeet_capi_vad_stream_begin` / `_feed_json` / `_reset` / `_free`, whose
    JSON is `{"frame_sec":0.032,"first_frame":N,"events":[{"type":"start","time":…},
    {"type":"end","time":…}]}`, reported **late** by design (`start` after
    `min_speech`, `end` after `min_pause`, times may precede this call).
  - `parakeet_capi_diarize_stream_*` with latency modes 0.32 s … 21.12 s.
  - `parakeet_capi_transcribe_and_diarize_json(asr, diar, pcm, …)` returning
    `{"speakers":N,"utterances":[{speaker,text,start,end,conf}],…}`.
  - `parakeet_capi_sas_stream_begin_latency(asr, diar, latency)` /
    `_feed(pcm, is_last, out)` returning committed utterances with speakers.
- Models are user-supplied; the standard bundle carries `asr`, `diar`, `vad`.

## Goals / Non-Goals

**Goals**: model-based speech detection with no regression when absent; optional
speaker labels that are stable, honest about uncertainty, and usable in the
caption strip and SRT.

**Non-Goals**: cross-session speaker identity / voice enrollment (`voice`
component and registry are deferred), diarization latency below the model's
0.32 s floor, and labels in the WebVTT/SEI output path (not implemented).

## Decisions

### VAD events are timestamps, not signals

Because events arrive late and can describe audio already delivered, the worker
keeps a **rolling 30 s mono buffer** at 16 kHz. When an `end` event for
`[start, end]` arrives, the segment is sliced from that buffer by timestamp.
Alternative (segment "now" when `end` fires) rejected: it clips the tail and
starts late.

### VAD model resolution order

1. explicit `vad_path` (standalone `silero-vad-f16.gguf`);
2. the ASR bundle's `vad` component;
3. no VAD → the existing energy gate.

An explicit path wins so a plain ASR model can be paired with the bundle's VAD.
Failure at any step logs once and falls back to the gate.

### Segmentation runs at a fixed 16 kHz frame

VAD wants 16 kHz mono; the worker already resamples to that. The rolling buffer
stores the resampled audio, so slicing needs no second resample and the VAD
stream consumes the same blocks the transcriber would.

### Speaker labels, two paths

- **Segmented**: `transcribe_and_diarize_json(asr_ctx, diar_ctx, segment)` for
  each finished segment. Simplest, reuses the existing segment pipeline, and the
  diarization window equals the caption line (weak on 6 s of audio, acceptable
  for two-speaker dialogue; the model card recommends longer windows).
- **Streaming**: `sas_stream_begin_latency(asr, diar, latency)` **replaces** the
  EOU stream when labels are enabled, because attribution has to advance with
  the words. Default latency `VERY_LOW` (0.64 s); `ULTRA_LOW` (0.32 s) for
  fresher but less accurate labels.
- Rejected: running the EOU stream and diarization separately and merging by
  timestamp — two clocks, two failure modes, and the merge is guesswork.

### Labels are presentation

The model reports an integer speaker index. The plugin maps it to
`Speaker N` (1-based) per filter instance, stable for the session, and prefixes
the caption text. Grouping: consecutive utterances from the same speaker with a
gap under 1.5 s extend the previous line instead of repeating the label.

No cross-session identity is claimed; numbering restarts with the filter. The
voice registry/naming path is a separate future change.

### Honest degradation

Labels are shown only when a diarization model is present and the model reports
more than one speaker. Otherwise captions appear unlabelled and the status says
why (`labels off: no diarization model`, `labels off: single speaker`). This
mirrors the "no audio" status added for stalled sources.

## Risks / Trade-offs

- **Short-window diarization is unreliable** → prefer streaming `sas` for
  conversations; document that segmented labels are coarse. Show a single label
  only when the model actually separates voices.
- **Latency grows with labels** → latency mode is a property, default 0.64 s,
  and the status states the mode in use.
- **VRAM** → the diarization model is ~110 MB plus runtime; a failed load must
  fall back to unlabelled captions, not to no captions.
- **Speaker index churn** → indices are stable per session by model design; do
  not attempt to re-identify or merge speakers across pauses.
- **VAD buffer memory** → 30 s × 16 kHz × 4 B ≈ 1.9 MB per filter; bounded.

## Migration Plan

Additive and per-filter: with no VAD path and labels off, behaviour is exactly
the current one. Turning VAD on changes only how pauses are detected; turning
labels on is the only path that swaps the streaming session, and it is explicit.

## Open Questions

Deferred: naming speakers from the `voice` component / registry, per-speaker
colours in the text source, and whether segmented mode should use a longer
diarization window than the caption line.
