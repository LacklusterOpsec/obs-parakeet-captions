# Tasks

## 1. Repository and build scaffold

- [ ] 1.1 Add the obs-plugintemplate files (`CMakeLists.txt`, `buildspec.json`,
  `cmake/`, `src/plugin-main.cpp`) pinned to OBS 33.x, and verify
  `cmake --preset windows-x64` configures without errors
- [ ] 1.2 Build once end to end with `cmake --build --preset windows-x64` and
  verify a plugin DLL is produced under `build_x64`
- [ ] 1.3 Verify the built DLL exports `obs_module_load`, `obs_module_unload`
  and `obs_module_ver` with `dumpbin /exports`, so a load failure is caught
  before OBS is involved
- [ ] 1.4 Write `README.md` with build, install-to-OBS, and model-path steps, and
  verify every command in it runs as written on this machine

## 2. Plugin skeleton

- [ ] 2.1 Register the `parakeet-captions-filter` source info as an audio filter
  and verify `obs_module_load` succeeds (OBS log shows the module loaded)
- [ ] 2.2 Register the `parakeet-captions-display` source info as a text-capable
  source and verify both appear in OBS's filter/source lists
- [ ] 2.3 Implement filter create/destroy with per-instance state (stable id,
  attached source name) and verify adding and removing the filter twice leaves
  no leaked objects (destroy path exercised, no crash)
- [ ] 2.4 Add a plugin logger using `blog()` with an INFO/DEBUG level split and
  verify messages appear in the OBS log with the plugin prefix

## 3. Audio tap and buffering

- [ ] 3.1 Implement the audio callback that reads only the non-NULL float
  planes from `obs_audio_data` (up to `MAX_AV_PLANES`), downmixes to mono,
  resamples to 16 kHz and pushes into a single-producer/single-consumer ring;
  verify a host-free test feeds 1, 2 and 8 planes with NULL gaps and produces
  correct mono output without touching a NULL plane
- [ ] 3.2 Verify bit-exact pass-through with the harness over at least 1 s of
  signal and both channel values unchanged
- [ ] 3.3 Add drop-oldest overflow behaviour and verify that a stalled consumer
  drops data without blocking the producer (harness test with a paused reader)
- [ ] 3.4 Document the ring contract in `src/capture/README.md` and verify the
  documented invariants match the implementation's asserts

## 4. In-process transcription (segmented)

- [ ] 4.1 Load `parakeet.dll` at filter start, resolving its directory for
  dependent DLLs, and verify a missing path reports an error in the properties
  UI without affecting audio
- [ ] 4.2 Load a configured GGUF (and bundle component) through the C API and
  verify `parakeet_capi_abi_version()` and model load are logged
- [ ] 4.3 Implement the worker thread that drains the ring and transcribes a
  finished segment, using parakeet.cpp's Silero VAD for pause detection, and
  verify the 11.55 s sample produces the expected transcript
- [ ] 4.4 Add language and decoder selection to the request path and verify a
  monolingual model ignores the setting while a prompt model accepts it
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

## 6. Caption state and display

- [ ] 6.1 Implement the plugin-wide caption registry with snapshots and verify
  two filters keep independent entries (unit test)
- [ ] 6.2 Render committed plus partial lines in the display source with rolling
  limits and verify the on-screen output matches the configured line and age
  limits
- [ ] 6.3 Apply styling properties (font, size, color, outline, background,
  alignment) and verify changes appear within one frame without restarting OBS
- [ ] 6.4 Apply the recording offset and verify caption timing matches a
  recording that started after the filter
- [ ] 6.5 Add stale-line expiry and verify lines disappear after the configured
  silence period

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
