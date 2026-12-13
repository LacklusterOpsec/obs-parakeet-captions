# Tasks

## 1. Bindings

- [x] 1.1 Bind `parakeet_capi_vad_stream_begin` / `_feed_json` / `_reset` /
  `_free` in `parakeet-api` and verify a VAD context opens on the bundle's `vad`
  component
- [x] 1.2 Bind `parakeet_capi_transcribe_and_diarize_json` and verify its JSON
  shape (`speakers`, `utterances[].speaker/text/start/end`) against a real call
- [x] 1.3 Bind `parakeet_capi_sas_stream_begin_latency` / `_feed` / `_free` and
  verify an utterance with a speaker index is returned for two-voice audio
- [x] 1.4 Add unit tests for the new JSON parsers (VAD events, diarization
  utterances) using captured documents, and verify they pass with `check-api`

## 2. VAD models

- [x] 2.1 Add a `vad_path` property plus resolution order (explicit path → bundle
  `vad` component → none) and verify each branch selects the expected source
- [x] 2.2 Open a VAD streaming session lazily in the worker and verify the log
  names which VAD source is in use
- [x] 2.3 Fall back to the energy gate when the VAD model is missing or fails,
  and verify captions still appear with a status explaining the fallback

## 3. VAD-driven segmentation

- [x] 3.1 Add a rolling 30 s mono buffer at 16 kHz and verify it retains audio
  across the late event window (unit test with synthetic timestamps)
- [x] 3.2 Parse `start`/`end` events and slice segments by their timestamps, and
  verify a start reported 0.4 s late still includes that audio
- [x] 3.3 Apply the minimum-speech and maximum-segment limits to VAD regions and
  verify a short blip produces no caption while continuous speech is cut
- [x] 3.4 Keep the energy gate as the fallback path and verify behaviour is
  unchanged when no VAD is configured

## 4. Speaker labels

- [x] 4.1 Add `diar_path`, `labels_enabled` and `diar_latency` properties and
  verify they persist and are reported in the status
- [x] 4.2 Attribute segmented captions with `transcribe_and_diarize_json` and
  verify two-speaker audio yields distinct labels
- [x] 4.3 Attribute streaming captions with `sas_stream_*` (replacing the EOU
  stream when labels are on) and verify labelled words arrive while speaking
- [x] 4.4 Map model indices to `Speaker N` per instance and verify stability when
  a speaker returns after another has talked
- [x] 4.5 Group consecutive same-speaker utterances (gap < 1.5 s) and verify the
  label is not repeated for one continuous turn
- [x] 4.6 Suppress labels when there is no diarization model or a single speaker,
  and verify captions still appear with the reason in the status

## 5. Presentation and export

- [x] 5.1 Prefix caption lines with the label and verify the text source shows
  `Speaker N: …` with the configured line limits
- [x] 5.2 Include the label in SRT cues when labels are enabled and verify the
  cue text matches the on-screen line

## 6. Verification and docs

- [x] 6.1 Verify a two-speaker clip end to end (audio in, labelled lines out, SRT
  written) and record the observed latency in the README
- [x] 6.2 Verify VAD-only mode (labels off) on a quiet speaker and confirm it
  produces lines the energy gate previously missed
- [x] 6.3 Update the README with model requirements, properties and the label
  format, and verify every documented command runs as written
- [x] 6.4 Run the 10-minute soak with VAD + labels enabled and verify memory and
  handles stay flat

## Workflow follow-up

- Archive this change after the manual verification above.
- Run `openspec validate --strict` before archiving.
