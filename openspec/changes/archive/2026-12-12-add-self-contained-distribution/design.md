# Design

## Context

- The collision is real and reproducible: `parakeet.dll` imports `ggml.dll`,
  `ggml-base.dll`, `ggml-cpu.dll`; obs-localvocal ships the same base names from
  its whisper build, so whichever loads first wins and the other fails with
  `error 127` (verified on this machine).
- ggml's targets are plain `ggml-base` and `ggml` (plus `ggml-cpu`/`ggml-cuda`
  subdirectories), with no `OUTPUT_NAME` override of their own. Import libraries
  follow `OUTPUT_NAME`, so renaming the output renames the import automatically.
- Toolchain present: MSVC 2022 Build Tools, CMake 3.31, CUDA 13.5 (`nvcc`), and
  the parakeet.cpp source at `C:\src\parakeet.cpp` (commit `01abde8`).
- Hugging Face tree API returns `{path,size,lfs:{oid,size}}` per file, where
  `lfs.oid` is the SHA-256 of the file — enough for a catalogue and verification
  without downloading anything first.
- `hf` CLI exists here, but requiring Python inside an OBS plugin is a
  dependency the plugin cannot enforce.

## Goals / Non-Goals

**Goals**: a package that works beside any other plugin; a runtime that cannot be
shadowed; models obtainable in-app with size, integrity and cancel; no weights in
the package.

**Non-Goals**: a CPU-only package variant (possible later), mirrors other than
Hugging Face, and automatic model selection without user confirmation.

## Decisions

### Vendor parakeet.cpp with FetchContent, pinned

`FetchContent_Declare(parakeet GIT_REPOSITORY … GIT_TAG <commit> …)` with options
`PARAKEET_BUILD_SERVER=OFF`, tests off, CUDA on, shared ggml on. A local
`PARAKEET_SOURCE_DIR` cache variable overrides the fetch for offline builds and
for iterating on a checkout. Alternative: git submodule — rejected because it
forces every clone to fetch ~100 MB and makes the pin easy to drift.

### Rename the runtime DLLs instead of linking statically

After `add_subdirectory`, set `OUTPUT_NAME` on `ggml`, `ggml-base`, `ggml-cpu`
and `ggml-cuda` to `pkc_ggml*`. The import libraries and therefore parakeet.dll's
import table use the new names, so no other plugin can shadow them.

Alternative considered: a fully static build (parakeet + ggml inside the plugin
DLL). Rejected as the default because ggml-cuda is ~300 MB: the plugin DLL would
be that size, OBS would map it at startup, and every parakeet update would mean
relinking the whole plugin. The renamed-shared build keeps today's granularity
and is a much smaller delta; a static build stays possible for a single-file
distribution later.

### Ship the runtime in the plugin's data directory

`data\obs-plugins\obs-parakeet-captions\bin\` holds `parakeet.dll` and
`pkc_ggml*.dll`. With no `library_path` set, the plugin resolves it via
`obs_get_module_data_path()` + `bin\parakeet.dll`; loading already registers that
directory for dependents. An explicit path still wins, so a user-built runtime
can replace the bundled one.

### Native HTTP downloader, not a shell-out to `hf`

WinHTTP gives progress, cancellation, `Range` resume and streaming SHA-256 in
the same process, with no Python dependency and no console window. Spawning `hf`
would be less code but worse failure modes (interpreter missing, stdout parsing,
no progress inside OBS). The README documents `hf download` as the CLI
alternative for people who prefer it.

### Catalogue from the tree API, licences from a static map

The tree endpoint supplies name, size and digest per file. It does not say which
licence applies to which file, so the plugin keeps a small map (TDT/CTC →
CC-BY-4.0, ultra → CC-BY-4.0 with Moondream attribution, `realtime_eou_*` →
NVIDIA Open Model License, `nemotron-*` → OpenMDW-1.1) and shows it beside each
entry. Files without `lfs.oid` (small non-LFS blobs) are shown but not offered
for download as models.

### Downloads run on their own thread

A worker owned by the filter performs the transfer, updates a progress string,
and checks a cancel flag between chunks. The UI (properties) starts it and reads
the status; no OBS audio or graphics thread is involved, and a failure only sets
the status.

### Model directory

`%APPDATA%\obs-studio\plugin_config\obs-parakeet-captions\models\`, the same
convention obs-localvocal uses. The path is shown in the properties pane.

## Risks / Trade-offs

- **Build cost** → first build now compiles ggml + CUDA: tens of minutes and
  several GB of intermediates. Mitigation: FetchContent cache, document it, keep
  the local-source override.
- **Package size** → ~300 MB of runtime DLLs. Mitigation: state it in the README;
  the CPU-only variant is a possible follow-up.
- **CUDA toolkit drift** (13.5 here) → pin/document the toolkit version; the
  runtime is built locally, so a mismatch is a build error, not a runtime one.
- **Hugging Face API or CDN changes** → treat the catalogue as best-effort and
  keep manual paths working; verification failures never auto-delete a user file
  without reporting.
- **Interrupted or metered downloads** → explicit confirmation with size, resume,
  cancel; partial files are kept, not silently discarded.
- **Digest mismatch** → file is moved aside/quarantined and the model is not
  selectable; never load an unverified file silently.

## Migration Plan

1. Add the vendored build; the plugin keeps loading an explicit `library_path`
   when set, so existing configurations are unaffected.
2. Ship the runtime in the package; change the default resolution to the bundled
   path.
3. Add the catalogue/downloader; existing manually downloaded models keep working
   through the path field.
4. Rollback: delete `bin\` and set `library_path` to a previous `parakeet.dll`;
   the downloader is inert without user action.

## Open Questions

Deferred: whether to also ship a CPU-only runtime package, whether to support
mirrors beyond Hugging Face, and whether to auto-select a model on first run.
