# Proposal

## Why

Two gaps remain in the shipped captioner, both visible on real material:

- **Segmentation is an energy gate.** A fixed RMS threshold mis-cuts quiet
  speakers, clips on music, and fires on noise. parakeet.cpp ships Silero VAD,
  including a streaming variant, and the standard bundle already contains a
  `vad` component — the model-based detector is available and unused.
- **Every caption is anonymous.** Podcasts, interviews and calls have several
  speakers, and obs-localvocal's users expect labels. parakeet.cpp exposes
  diarization and speaker-attributed streaming ASR, so the words we already
  produce can carry a speaker index.

## What Changes

- Optional **VAD model**: the standard bundle's `vad` component, or a standalone
  `silero-vad-f16.gguf`. When configured, speech regions come from it instead of
  the RMS gate; otherwise behaviour is unchanged.
- Because VAD events are reported *late*, the worker keeps a rolling audio
  buffer and slices segments by the event timestamps it receives.
- Optional **speaker labels** on committed lines, with two paths:
  - segmented mode: per-segment `transcribe_and_diarize_json` (ASR + diarization
    context);
  - streaming mode: speaker-attributed streaming ASR (`sas_stream_*`), which
    replaces the EOU stream when labels are enabled.
- Labels render as `Speaker N:` prefixes; consecutive lines from the same
  speaker are grouped, and indices stay stable within a session.
- Filter properties gain VAD model, diarization model, latency mode and a
  labels toggle. Missing or failing models degrade to the current behaviour
  with a reported reason.

## Capabilities

### New Capabilities

- `speech-vad`: model-based speech detection (bundled or standalone model),
  late-event handling through a rolling buffer, and a defined fallback when no
  VAD model is configured or it fails.
- `speaker-labels`: attributing committed words to speakers, presenting the
  labels the way a caption strip needs, and keeping them stable and honest when
  the model cannot separate voices.

### Modified Capabilities

(none — `caption-transcription`'s pause-based segmentation requirement keeps its
observable contract; VAD only changes how the pause is detected)

## Impact

- `parakeet-api`: new bindings for `vad_stream_*`, `diarize_stream_*`,
  `transcribe_and_diarize_json` and `sas_stream_*`.
- `caption-worker`: a rolling PCM buffer, a VAD-driven segmentation path, and a
  speaker-attributed streaming path.
- `caption-text` / display: label prefixes and grouping.
- Properties, locale, README, and tests.
- Runtime: another GGUF model (diar ~110 MB, vad ~few MB) and more GPU work;
  latency increases in streaming mode with labels, by design (configurable).
