# Design

## Context

The Models tab is a `QTableWidget` built in `src/manager-dialog.cpp`, populated
from the cached Hugging Face catalogue and local `.gguf` files. It had no
sorting and no recommendation guidance. The vendored parakeet.cpp docs provide
family/quantization size, accuracy and speed notes; the README records local
CUDA benchmarks for `realtime_eou_120m-v1-q8_0`.

## Goals / Non-Goals

**Goals**: a transparent, deterministic default ordering that surfaces good
live-caption choices first; clickable sorting on every column; numeric Size and
Score ordering; no regression to filtering, selection, download state or row
actions.

**Non-Goals**: performing live benchmarks inside the plugin; changing the
catalogue source or download selection logic; changing the native properties
pane.

## Decisions

### Heuristic rating table in `model-store.c`

`pc_model_rate(filename, out)` strips `.gguf` and the quantization suffix
(`f32`, `f16`, `q8_0`, `q6_k`, `q5_k`, `q4_k`, `packed`), rejects helper
models (Silero/Ultra/Redux VAD, Nemotron diarization), and matches a family
profile to base speed/quality scores (0–10). Quantization factors adjust for
size/accuracy/speed trade-offs; `score = sqrt(speed * quality)` so the balance
favours models strong in both dimensions. The function returns 0 for helpers
and unknown local files, which the UI renders as `n/a` with score key `-1`.
The table lives in C so it is testable without Qt/OBS.

### Sortable table item with numeric keys

A small `ModelTableItem` subclass overrides `operator<`: numeric sort keys are
used when both items carry one (Size in bytes, Score, State rank), with
case-insensitive text comparison for text columns and as tie-breaker. This
avoids lexicographic pitfalls such as `1.28 GB` sorting before `582 MB`.

### Manual header-click sorting

Sorting is kept disabled in `QTableWidget`; header `sectionClicked` is wired to
`on_header_clicked`, which toggles the column/direction and calls `sort_models`.
This keeps live State text updates from reordering rows on every 250 ms tick,
and lets `sort_models` reapply the text filter and restore the selected model by
name after `sortItems`. The default is `ColScore`, descending.

## Risks / Trade-offs

- Scores are heuristic and can be debated for individual models; the UI
  tooltip, locale strings and README explicitly state they are estimates, not
  measurements on the user's PC.
- Helper rows appear at the bottom in descending order but can move to the top
  when ascending; their `n/a` text keeps them distinguishable.
- The score table must be updated when new model families appear; unknown files
  degrade gracefully to `n/a`.
