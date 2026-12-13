# Tasks

## 1. Vendored build

- [x] 1.1 Clone the pinned commit and build the runtime as its own project
  (`native/fetch-runtime.ps1`, `native/build-runtime.ps1`) with server/tests
  off, and verify a clean configure and build succeed
- [x] 1.2 Build ggml shared with CUDA on and verify the runtime loads its own
  backends (the plugin loads the DLL at runtime, it does not link it)
- [x] 1.3 Record the runtime source commit (fetch script + README) and verify
  the plugin logs the runtime path it loaded
- [x] 1.4 Verify configuring against a local `PARAKEET_SOURCE_DIR` checkout
  works without a network fetch

## 2. Unique runtime names

- [x] 2.1 Set `OUTPUT_NAME` to `pkc_ggml*` for the ggml targets after
  `add_subdirectory` and verify the produced file names
- [x] 2.2 Verify `dumpbin /dependents` on the runtime contains no bare
  `ggml*.dll` names (build-time check)
- [x] 2.3 Load the plugin in OBS with obs-localvocal enabled and verify both
  plugins work and the runtime ABI is reported

## 3. Runtime resolution and packaging

- [x] 3.1 Resolve the default runtime from `obs_get_module_data_path()` + `bin\`
  and verify a fresh install needs no path configuration
- [x] 3.2 Keep `library_path` as an override and verify a user-built DLL takes
  precedence
- [x] 3.3 Report runtime path, ABI and model in the status pane and verify on a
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
