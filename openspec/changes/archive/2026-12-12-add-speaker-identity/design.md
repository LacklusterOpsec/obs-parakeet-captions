# Design

## Context

- The plugin maps diarization indices to `Speaker N` per filter instance
  (`speaker-map.c`). Indices are per-call; observed churn relabels a voice
  mid-session.
- The ABI (11, additive since 9/10) exposes:
  - a `voice` speaker encoder, present in `parakeet-bundle-standard` and as a
    standalone voice-detect GGUF;
  - `parakeet_capi_speaker_embed_pcm(ctx, pcm, n, rate, &emb, &dim)`;
  - `speaker_registry_new/_add_embedding(_fp)/_save/_load/_set_strict`,
    `speaker_encoder_family`, `speaker_identity`;
  - named attribution: `transcribe_and_diarize_named_json` (per-utterance
    `name`/`name_score`), `scene_stream_begin_speaker`;
  - `speaker_identify_pcm_json`, `speaker_enroll`, and `speaker_last_warning`.
- The reference CLI uses the same code: `scene --speakers … --registry …
  --speaker-threshold` with a 0.5 default and a note that ECAPA wants ~0.7.

## Goals / Non-Goals

**Goals**: the same voice keeps one label across index changes, restarts and
both attribution paths; the decision is measurable (score) and degrades to the
current behaviour without an encoder.

**Non-Goals**: user-facing naming in this change, cross-session sharing between
machines, identity across different encoder checkpoints, and separating voices
that genuinely sound alike (below threshold).

## Decisions

### Embeddings are the identity, indices are a hint

For each utterance, slice its PCM from the rolling buffer and embed it. Match by
cosine against the bank. The diarization index is used only to seed a match on
the first utterance of an unknown voice and to break ties at equal scores; it is
never the label key.

Alternative (current): index mapping — rejected, it is the bug.

### Bank of centroids, not raw samples

Each speaker holds a centroid (running mean, capped at 16 embeddings) and a
sample count. Cosine against centroids keeps memory at `speakers × dim × 4 B`
(~16 × 256 × 4 B). A cap prevents a long monologue from freezing the centroid.

### Threshold is a property, with the score visible

Default **0.70** (ECAPA range). Range 0.30–0.95. Every match logs
`score=0.83` at debug and the status shows the last score, so a user can raise
it when two people merge and lower it when one person splits.

### Enrollment is automatic and bounded

An embedding below threshold on every entry creates the next `Speaker N` and
adds it. At 16 speakers new voices fall back to the best match (never unbounded
growth). Encoder failures fall back to the index mapping for that utterance.

### Persistence keyed by encoder, not by filter

The bank is stored as JSON in the plugin configuration directory
(`speakers.json`), tagged with the encoder family and weights hash. On load, a
family mismatch starts empty and logs; a weights mismatch warns. This is what
makes names survive a restart without pretending identity across models.

### Both paths embed per utterance

- Segmented: the diarized call already slices a 15 s context window; per
  utterance we slice the same window's range for the embedding.
- Streaming: the SAS path gains a 30 s rolling buffer (`rolling-audio.c`) so an
  utterance's PCM is available when its words are committed.

### Fallback is explicit

No `voice` component and no `speaker_path` → index mapping, and the status says
`labels: index mode (no speaker encoder)`. The existing single-voice suppression
stays: labels appear only once two distinct bank entries exist.

## Risks / Trade-offs

- **Encoder cost per utterance** → it is a small encoder over the utterance, not
  the whole window; measure on the soak before shipping, and keep the buffer
  slicing bounded.
- **Threshold tuning** → two similar voices may merge (raise it) or one voice
  may split (lower it). The score is exposed for that reason.
- **Encoder availability** → the standard bundle has `voice`; a plain ASR model
  does not, hence the explicit `speaker_path` and the documented fallback.
- **Persistence drift** → an encoder update invalidates old embeddings; the
  fingerprint check turns that into "start empty", not wrong labels.

## Migration Plan

Additive: with no encoder configured, behaviour is exactly today's (index mode).
Enabling it adds properties and a registry file; deleting `speakers.json`
resets names.

## Open Questions

Deferred: rename/merge UI, per-speaker colours, and whether to seed the bank
from an enrolled set (the CLI's `enroll`) so recurring guests keep their names.
