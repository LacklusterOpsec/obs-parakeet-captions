# Proposal

## Why

Speaker labels map a **model index** to `Speaker N`. Those indices are assigned
per call, and the model renumbers voices when the active speaker set changes —
after a long solo stretch, after a stream restart, or between segmented
windows. Observed on the two-voice clip: "Hello there." was `Speaker 1`, then
the same voice continuing as "This is the first speaker." came back as
`Speaker 2`.

The result is worse than no labels: a viewer is told the wrong person is
speaking, and the SRT records it. The archived change documented this as a
caveat because following an index change needs identity, not attribution.

That identity layer is already shipped in the ABI: a `voice` speaker encoder
(present in `parakeet-bundle-standard`), speaker embeddings
(`parakeet_capi_speaker_embed_pcm`), a registry with save/load and encoder
fingerprinting, and named attribution entry points
(`transcribe_and_diarize_named_json`, `scene_stream_begin_speaker`). The plugin
uses none of it.

## What Changes

- **Identity comes from audio.** Each attributed utterance is embedded with the
  speaker encoder and matched against a per-filter bank of speaker centroids;
  the label follows the voice, not the diarization index.
- A **threshold** (default 0.70, ECAPA-tuned) decides same-or-new speaker, with
  the similarity reported in the status so it can be tuned.
- Unknown voices are **enrolled** as `Speaker N` on first sight and reused
  afterwards; the bank is bounded.
- The bank **persists** next to the model configuration so names and voices
  survive restarts, with the encoder fingerprint checked so two different
  encoders never share a registry.
- The diarization index remains a **fallback and a hint**: with no encoder, or
  when embedding fails, labels fall back to the current index mapping and the
  status says so.
- An explicit `speaker_path` may point at a standalone voice-detect GGUF; empty
  uses the bundle's `voice` component.

Not in scope: naming speakers from a UI (rename/merge), cross-user voice
sharing, and identity across different encoder models.

## Impact

- New capability behaviour in `speaker-labels` (stability requirement replaced,
  identity requirements added).
- New properties: `speaker_path`, `speaker_threshold`.
- Worker: one encoder pass per utterance; a rolling buffer for the streaming
  path (the segmented path already has one).
- A registry file in the plugin configuration directory.
