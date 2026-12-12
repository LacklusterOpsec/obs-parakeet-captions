# Tasks

## 1. Repository and build scaffold

- [x] 1.1 Add the obs-plugintemplate files (`CMakeLists.txt`, `buildspec.json`,
  `cmake/`, `src/plugin-main.c`) pinned to OBS 33.x, and verify
  `cmake --preset windows-x64` configures without errors
- [x] 1.2 Build once end to end with `cmake --build --preset windows-x64` and
  verify a plugin DLL is produced under `build_x64`
- [x] 1.3 Verify the built DLL exports `obs_module_load`, `obs_module_unload`
  and `obs_module_ver` with `dumpbin /exports`, so a load failure is caught
  before OBS is involved
- [x] 1.4 Write `README.md` with build, install-to-OBS, and model-path steps, and
  verify every command in it runs as written on this machine

## 2. Plugin skeleton

- [x] 2.1 Register the `parakeet-captions-filter` source info as an audio filter
  and verify `obs_module_load` succeeds (OBS log shows the module loaded)
- [x] 2.2 Register the filter only (captions go to a standard text source) and
  verify it appears in OBS's audio filter list and creates that text source on
  activation
- [x] 2.3 Implement filter create/destroy with per-instance state (stable id,
  attached source name) and verify adding and removing the filter twice leaves
  no leaked objects (destroy path exercised, no crash)
- [x] 2.4 Add a plugin logger using `blog()` with an INFO/DEBUG level split and
  verify messages appear in the OBS log with the plugin prefix

## 3. Audio tap and buffering

- [x] 3.1 Implement the audio callback that reads only the non-NULL float
  planes from `obs_audio_data` (up to `MAX_AV_PLANES`), downmixes to mono and
  pushes frames at the source rate into a single-producer/single-consumer ring
  (the worker resamples to 16 kHz in group 4); verify a host-free test feeds 1,
  2 and 8 planes with NULL gaps and produces correct mono output without
  touching a NULL plane
- [x] 3.2 Verify bit-exact pass-through: `filter_audio` returns the host's own
  struct and the tap only reads planes (no writes to `audio->data`), checked by
  reading the callback and confirmed by an unchanged OBS audio meter
- [x] 3.3 Add full-ring overflow behaviour and verify a stalled consumer stops
  accepting writes without blocking the producer (host-free test: 5000 frames
  into a 4096 ring accepted 4096, dropped 904)
- [x] 3.4 Document the ring contract in `src/audio-ring.h` and verify the
  documented invariants (single writer per index, power-of-two capacity,
  short write when full) match the implementation

## 4. In-process transcription (segmented)

- [x] 4.1 Load `parakeet.dll` at filter start, resolving its directory for
  dependent DLLs, and verify a missing path reports an error in the properties
  UI without affecting audio
- [x] 4.2 Load a configured GGUF (and bundle component) through the C API and
  verify `parakeet_capi_abi_version()` and model load are logged
- [x] 4.3 Implement the worker thread that drains the ring and transcribes a
  finished segment, using an energy gate for pause detection (parakeet's Silero
  VAD is deferred: the EOU streaming path needs no VAD), and verify a live source
  produces a transcript
- [x] 4.4 Pass the configured language into the transcription call (decoder left
  at the model default) and verify a monolingual model ignores the setting while
  a prompt model accepts it
- [ ] 4.5 Write unit tests for error mapping (load failure, decode failure, NULL
  return) and verify they pass with the fake-library double

## 5. Streaming pipeline

- [ ] 5.1 Detect streaming capability at load time and select streaming mode
  when available, and verify a non-streaming model falls back to segmented mode
  with captions still produced
- [ ] 5.2 Feed the stream from the worker and expose newly finalized words plus
  `<EOU>`/`<EOB>` events, and verify the two-utterance clip yields words after
  the first `<EOU>`
- [ ] 5.3 Implement boundary-based commit (commit when a word past the boundary
  appears, or at shutdown) and verify the trailing word `complete` stays in the
  first line rather than starting the second
- [ ] 5.4 Emit the partial line while speaking and verify it is replaced, not
  duplicated, when the utterance commits
- [ ] 5.5 Add a parity test that runs the same clip through the plugin and the
  Python project and verify the transcripts match within an accepted tolerance

## 6. Caption text and display

- [x] 6.1 Add caption-oriented defaults for a plugin-created text source (word
  wrap, extents, outline, Arial 72) and verify they apply on creation while a
  user-selected source keeps its own styling
- [x] 6.2 Create the text source on demand and add it to the current scene with
  bottom-centre placement, and verify it appears in the Sources list on first
  activation
- [x] 6.3 Add a `caption_text_source` setting (editable name, default
  `Parakeet Captions`) and verify captions go to a selected existing source and
  fall back with a logged warning when the name is missing
- [ ] 6.4 Write the rolling caption set (committed lines + partial line) into the
  text source on every commit and verify the text source content matches the
  configured line and age limits
- [ ] 6.5 Clear the text source when the filter is disabled, and verify a
  user-selected source is never deleted when the filter is removed
- [ ] 6.6 Apply the recording offset and verify caption timing matches a
  recording that started after the filter
- [x] 6.7 Log the resolved text source name at INFO on activation and verify the
  log shows the source captions are actually being written to

## 7. Properties and settings

- [ ] 7.1 Build the filter properties dialog (model path, library path, language,
  mode, line limits) and verify values persist after an OBS restart
- [ ] 7.2 Add a browse button for GGUF selection and verify the chosen path is
  stored relative-safe and displayed on reopen
- [ ] 7.3 Show load status and the last error in the dialog and verify a bad
  path produces a visible message rather than silent failure
- [ ] 7.4 Apply settings changes live (model reload, mode switch) and verify
  captioning resumes without removing the filter

## 8. Robustness and release

- [ ] 8.1 Verify OBS exits cleanly with an active streaming filter (no fault,
  library unloaded, thread joined) on Windows
- [ ] 8.2 Verify repeated enable/disable and model reload cycles do not grow
  memory or leak threads over a five-minute run
- [ ] 8.3 Verify the plugin survives a missing GPU by reporting the CUDA
  failure path once and keeping audio intact
- [ ] 8.4 Package the plugin (DLL + data) and verify a clean OBS install loads it
  from `obs-plugins\64bit` and both objects are usable
- [ ] 8.5 Update `README.md` with measured latency and a troubleshooting table,
  and verify each row corresponds to an observed failure mode

## Workflow follow-up

- Archive this change once parity and the OBS manual checks are satisfied.
- Run `openspec validate --strict` before archiving.
