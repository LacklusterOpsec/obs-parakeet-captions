# Tasks

## 1. Bindings and probes

- [x] 1.1 Bind `speaker_embed_pcm`, `free_floats`, `registry_new/_free/_add_embedding`
  and the encoder family/identity queries, and verify an embedding comes back
  from the bundle's `voice` component with a stable dimension
- [x] 1.2 Verify the binding and the reference CLI resolve the same encoder:
  the family and identity strings match what the CLI writes into its registry
- [ ] 1.3 Record the fingerprint rules the bank must enforce (family mismatch
  starts empty, weights mismatch warns) and cover them in the bank load tests

## 2. Identity module

- [ ] 2.1 Add a bank of speaker centroids with cosine matching, a bounded
  sample count and a 16-speaker cap, verified with synthetic vectors
- [ ] 2.2 Add threshold handling and return the decision score, verified above
  and below the threshold
- [ ] 2.3 Add save/load of the bank as JSON tagged with the encoder fingerprint,
  verified by round-tripping and by a mismatched-family load starting empty

## 3. Worker integration

- [ ] 3.1 Resolve the encoder (`speaker_path` → bundle `voice` → none) and log
  which source is in use
- [ ] 3.2 Segmented path: slice each utterance's PCM and identify it, verified
  on the two-voice clip
- [ ] 3.3 Streaming path: keep a rolling buffer for SAS utterances and identify
  them, verified on the same clip
- [ ] 3.4 Fall back to index labelling when no encoder is available, and report
  `labels: index mode` in the status

## 4. Properties and persistence

- [ ] 4.1 Add `speaker_path` and `speaker_threshold` properties, and verify they
  persist and are reported
- [ ] 4.2 Load the bank at worker start and save it on stop, verified across an
  OBS restart
- [ ] 4.3 Report the last match score in the status, verified by reading it
  while a known voice is matching

## 5. Verification

- [ ] 5.1 Build a three-voice clip where the middle speaker is brief, and verify
  labels stay one-per-voice across the index churn that the control (index mode)
  gets wrong
- [ ] 5.2 Verify a voice that returns after a long solo stretch keeps its label
- [ ] 5.3 Run the 10-minute soak with identity enabled and verify memory and
  handles stay flat, recording the encoder cost per utterance
- [ ] 5.4 Update the README with the encoder requirement, threshold guidance,
  persistence path and the index-mode fallback

## Workflow follow-up

- Archive this change after 5.1-5.3 pass.
- Run `openspec validate --strict` before archiving.
