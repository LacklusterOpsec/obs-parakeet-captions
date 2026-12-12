# Proposal

## Why

Two things still make the plugin harder to adopt than it should be:

1. **It cannot coexist with obs-localvocal.** Both need `ggml.dll`, and Windows
   resolves imports by base name, so whichever plugin loads first wins and the
   other fails with `error 127`. Today the workaround is "disable obs-localvocal"
   — unacceptable for a plugin meant to replace it.
2. **Models are the user's problem.** They must find the GGUF repo, pick a
   quantisation, download it outside OBS, and paste a path. Every path mistake
   surfaces as a load error in the properties pane.

## What Changes

- **Vendored runtime**: parakeet.cpp is built as part of this project at a
  pinned commit, with its shared libraries renamed (`pkc_ggml*.dll`) so their
  base names are unique. The plugin loads that runtime from its own data
  directory by default; an explicit path still overrides it.
- The package ships the runtime next to the plugin, so an install is
  self-contained and independent of any other plugin's DLLs.
- **Model catalogue**: the properties pane lists the models published in
  `mudler/parakeet-cpp-gguf` with name and size, and can download one into the
  plugin's model directory with progress, cancellation, resume and SHA-256
  verification against the Hugging Face metadata.
- No weights are bundled; the catalogue downloads them on demand and records the
  licence/attribution for each.

## Capabilities

### New Capabilities

- `bundled-runtime`: building and shipping a pinned parakeet.cpp runtime whose
  DLL names cannot collide, loading it by default, and reporting which runtime
  is in use.
- `model-catalog`: discovering the published models, downloading them safely
  (resume, verify, cancel, progress), storing them in a per-user directory, and
  failing without taking OBS or audio down.

### Modified Capabilities

(none — `caption-transcription`'s requirement "Model loads in-process" stays true;
the runtime simply comes from the plugin instead of a user-chosen folder)

## Impact

- Build: parakeet.cpp (and its vendored ggml) becomes a subproject, pinned by
  commit; CUDA is required for the GPU build; first build gets slower and larger.
- Package: roughly 300 MB of runtime DLLs (dominated by `pkc_ggml-cuda.dll`);
  an optional CPU-only build is much smaller.
- Runtime: default library path resolves under the plugin data directory;
  `parakeet.dll` stays replaceable for users who build their own.
- UI: model list, download button, progress/status; network egress to
  huggingface.co, and disk usage in the plugin config directory.
- Licensing: parakeet.cpp MIT; per-model licences (NVIDIA Open Model License for
  the EOU model, CC-BY-4.0 for Parakeet TDT) must be shown and preserved.
