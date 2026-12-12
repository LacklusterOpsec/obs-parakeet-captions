# Tasks

## 1. Vendored build

- [ ] 1.1 Add the parakeet.cpp subproject via FetchContent pinned to the recorded
  commit, with server/tests off and a local `PARAKEET_SOURCE_DIR` override, and
  verify a clean configure fetches and configures it
- [ ] 1.2 Enable the shared ggml build and verify the plugin links against the
  produced import libraries with CUDA on
- [ ] 1.3 Record the runtime source commit in the build metadata and verify the
  plugin logs it at load
- [ ] 1.4 Verify an offline configure works with `PARAKEET_SOURCE_DIR` set to the
  local checkout and no network access

## 2. Unique runtime names

- [ ] 2.1 Set `OUTPUT_NAME` to `pkc_ggml*` for the ggml targets after
  `add_subdirectory` and verify the produced file names
- [ ] 2.2 Verify `dumpbin /dependents` on the runtime contains no bare
  `ggml*.dll` names (build-time check)
- [ ] 2.3 Load the plugin in OBS with obs-localvocal enabled and verify both
  plugins work and the runtime ABI is reported

## 3. Runtime resolution and packaging

- [ ] 3.1 Resolve the default runtime from `obs_get_module_data_path()` + `bin\`
  and verify a fresh install needs no path configuration
- [ ] 3.2 Keep `library_path` as an override and verify a user-built DLL takes
  precedence
- [ ] 3.3 Report runtime path, ABI and model in the status pane and verify on a
  successful and a missing-runtime start
- [ ] 3.4 Extend `native/package.ps1` to include the runtime directory and verify
  the zip contains the plugin, runtime and data with the expected sizes

## 4. Catalogue

- [ ] 4.1 Fetch the Hugging Face tree for the model repository and parse
  `path`/`size`/`lfs.oid` into a catalogue, verified against a captured response
- [ ] 4.2 Add the licence/attribution map per model family and verify each listed
  model shows the correct licence
- [ ] 4.3 Mark locally downloaded models (matching digest) and verify the
  catalogue distinguishes present from absent files
- [ ] 4.4 Report catalogue failures without hiding local models and verify the
  properties pane still lists them offline

## 5. Downloader

- [ ] 5.1 Implement WinHTTP GET with `Range` resume to the plugin model
  directory, and verify an interrupted transfer resumes from the partial file
- [ ] 5.2 Stream SHA-256 while downloading and compare with `lfs.oid`, and verify
  a corrupted file is quarantined and reported
- [ ] 5.3 Add progress (transferred/total) and cancellation, and verify cancel
  keeps a resumable partial file
- [ ] 5.4 Run the transfer on a worker thread and verify captions keep running
  during a large download
- [ ] 5.5 Require explicit confirmation showing size before starting, and verify
  nothing is transferred until confirmed

## 6. UI and docs

- [ ] 6.1 Add the model list, download action and status to the filter
  properties, and verify they persist and are usable
- [ ] 6.2 Verify the reported model directory matches where the file lands and is
  shown to the user
- [ ] 6.3 Update the README with package size, CUDA requirement, model licences
  and the `hf download` alternative, and verify each documented command runs
- [ ] 6.4 Verify installing the package on a clean OBS (no parakeet-dist, no
  localvocal changes) produces working captions

## Workflow follow-up

- Archive this change after the clean-install verification.
- Run `openspec validate --strict` before archiving.
