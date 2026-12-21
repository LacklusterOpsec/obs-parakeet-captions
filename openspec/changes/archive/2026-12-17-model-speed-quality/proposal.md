# Proposal

## Why

The Models tab lists 82 catalogue entries with size, licence and state, but it
offers no guidance on which entry is a good speed/quality fit and no way to sort
by size or state. Users have to know model family names and quantization trade-offs
before choosing a download.

## What Changes

- Add a **Speed / Quality** column showing a 0–10 heuristic balance score for
  known captioning ASR models, with the speed/quality breakdown and caveat in
  the row tooltip and an explanatory header tooltip.
- Cover the published model families (streaming EOU/Nemotron, TDT, CTC, RNNT,
  1.1B models, Phonon, Ultra/Redux, bundles) with speed/quality base estimates
  and quantization adjustments; helper models (VAD/diarization) and unknown
  local files show `n/a` and sort to the bottom by default.
- Open the Models table sorted by **Speed / Quality** descending.
- Make every column header clickable for ascending/descending sorting, with
  numeric ordering for Size and Speed / Quality, semantic rank for State,
  case-insensitive text ordering, and preservation of the text filter and
  selected model.
- Add the `pc_model_rate` query and unit tests.

## Capabilities

### Modified Capabilities

- `model-manager-dialog`: add speed/quality guidance and default column sorting.

## Out of scope

- Measuring every model on every GPU; scores are explicitly documented as a
  heuristic estimate based on the vendored parakeet.cpp notes and README
  measurements, not a per-machine benchmark.
- Adding new catalogue entries, changing download behavior, or sorting the
  Speakers tab.

## Impact

- `src/model-store.c` / `model-store.h`: rating table and `pc_model_rate`.
- `src/manager-dialog.cpp`: new column, tooltips, sortable item subclass,
  header-click sorting, selection/filter preservation.
- `data/locale/en-US.ini`, README, model-manager-dialog spec, and
  `check-model-store` scratch-directory environment fix.
- Plugin build, `check-model-store`, `check-api`, `check-audio`, and an OBS UI
  smoke test were run; no model/runtime packaging changes.
