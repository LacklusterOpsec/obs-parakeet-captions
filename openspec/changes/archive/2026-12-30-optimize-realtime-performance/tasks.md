# Tasks

## 1. Streaming partials and EOU commit

- [x] 1.1 Extend `src/caption-worker.c` streaming JSON handling to parse the
  `"text"` delta alongside finalized `"words"`/events, maintain the open
  utterance text, and publish the open word without duplicating it after word
  finalization; verify with new/updated host parser tests (`check-api`) and a
  simulated stream feed covering open word -> finalized word -> EOU
- [x] 1.2 Patch the vendored parakeet.cpp streaming session to finalize the open
  word on `<EOU>`/`<EOB>` before resetting caches, add the additive EOU-flush
  capability flag to the runtime C API, and bind/feature-detect it in
  `src/parakeet-api.c`; verify with a direct runtime stream feed that the
  trailing word arrives in the same JSON document as the EOU event and that ABI
  11 compatibility/fallback remains intact
- [x] 1.3 Update `streaming_commit()` to commit immediately at EOU when the
  runtime flushes the trailing word and remove the fixed 1.2 s grace; implement
  the no-split older-runtime fallback; verify with host tests and the direct
  streaming harness that no trailing word spills into the next line and
  silence-after-EOU commits without a fixed delay
- [x] 1.4 Update README/performance notes for open-word partials and EOU commit
  behavior; verify no local machine paths or usernames are added

## 2. Stream warm-up, startup trim, wake and publish pipeline

- [x] 2.1 Add best-effort stream warm-up after model load (synthetic feed then
  `parakeet_capi_stream_reset()` with feature detection/fallback) and report a
  warming-up status/log; verify via direct runtime check and OBS startup log
  that first live speech does not incur the one-time cold-start stall and
  warm-up failure still starts captioning
- [x] 2.2 Add worker-only `pc_ring_keep_latest()` and trim the ring after
  model load/warm-up to about 0.5 s; extend audio ring host tests to cover
  keep-latest boundaries and verify `check-audio` and `check-api` pass
- [x] 2.3 Replace the worker's fixed `Sleep(10)` idle poll with an event-driven
  wake path (audio callback stays allocation-/lock-free, non-blocking and
  pass-through; worker owns wait/event lifetime); verify with host tests and a
  live idle-to-audio check that processing starts promptly
- [x] 2.4 Replace synchronous worker-thread text-source updates with a cached
  and coalesced UI-thread publisher that preserves committed lines and latest
  complete caption text across filter stop/destroy; verify with host tests where
  possible and OBS smoke testing under bursty partial updates
- [x] 2.5 Update README/performance notes for startup warm-up/trim, coalesced
  publishing, and event-driven wake; verify documentation matches behavior

## 3. Speaker-label attribution decoupling

- [x] 3.1 Add wrappers/feature detection in `src/parakeet-attrib.c/.h` for
  streaming diarization (`parakeet_capi_diarize_stream_*`, active segments/time)
  plus async speaker embedding, retaining a fallback when runtime exports are
  absent; verify build and `check-api`
- [x] 3.2 Implement the per-filter attribution path receiving resampled 16 kHz
  audio on its own worker/queue, updating diarization segments and speaker
  identity asynchronously while preserving `bank_lock`, the 16-speaker cap,
  tagged `speakers.json`, and rename/merge non-rewrite semantics; add host tests
  for segment/word attribution mapping and verify `check-api` passes
- [x] 3.3 Keep the EOU stream as the only streaming text path when labels are
  enabled: commit lines with labels when attribution is resolved and commit
  unlabelled without delay otherwise; segmented labels run ASR once on the new
  segment and reuse continuous diarization instead of 15 s combined
  re-transcription; verify with direct runtime checks, host tests, and OBS smoke
  tests for labels on/off, resolution late, and attribution failure
- [x] 3.4 Update `LabelsLatencyHint`, README, and performance notes to describe
  the new trade-off (text keeps EOU cadence; attribution adds compute and may
  lag/leave lines unlabelled; leaving labels off is fastest); verify locale
  key checks and no machine paths in docs

## 4. Defaults and Auto GPU preference

- [x] 4.1 Change the new-filter `max_segment_seconds` default to 3 in
  `filter_defaults()` while preserving saved values; verify with host/smoke
  checks that a new filter shows 3 s and an existing saved value is retained
- [x] 4.2 Make Auto select the first discrete GPU reported by `pc_pk_devices()`
  (falling back to iGPU only when no discrete GPU exists), add iGPU warning
  text/state, and keep explicit choices, unknown saved values, CPU warning, and
  deferred switching unchanged; verify CUDA/Vulkan device enumeration and OBS
  smoke test on available devices
- [x] 4.3 Update README/CONTRIBUTING/performance notes for the 3 s default and
  Auto preference; verify documentation matches behavior

## 5. Runtime rebuild, measurement and integration verification

- [x] 5.1 Rebuild `cuda12.9`, `cuda13.5`, and `vulkan` runtime variants with the
  EOU-flush patch and verify each with `check-cuda-arch.ps1` /
  `check-vulkan-runtime.ps1` / `check-device-runtime.ps1` plus ABI 11 and
  old-runtime fallback checks
- [x] 5.2 Run an idle-GPU benchmark of `realtime_eou_120m-v1` `q8_0`, `q6_k`,
  and `f16` plus low-risk runtime build option A/Bs; record results in
  `docs/obs-33.1.0-and-performance-review.md`; update `model-store.c`/README
  guidance only where measurements justify it and verify final numbers contain
  no machine paths
- [x] 5.3 Rebuild plugin and run host checks (`check-api`, `check-audio`, plus
  `check-sha256` and `check-model-store`); smoke-test in OBS: open-word
  partials, immediate EOU commit, startup after model switch, streaming and
  segmented labels, line-length default, Auto/iGPU warning; back up/restore user
  scene and `speakers.json` and leave OBS in the requested state
- [x] 5.4 Update `docs/obs-33.1.0-and-performance-review.md` and README with
  multi-filter duplicate loading/GPU-contention guidance and note VAD was not
  changed; verify documentation links and redaction rules
- [x] 5.5 Run `openspec validate optimize-realtime-performance --strict` and
  fix any spec/requirement/scenario validation issues before completion

## Workflow follow-up

- After implementation is reviewed, verify the change and archive it into the
  main specs before committing.
