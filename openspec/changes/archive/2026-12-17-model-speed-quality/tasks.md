# Tasks

## 1. Rating data and API

- [x] 1.1 Add `pc_model_rating` / `pc_model_rate` to `src/model-store.h/.c`
  with family speed/quality profiles, quantization adjustments, helper-model
  rejection and geometric-mean balance score
- [x] 1.2 Add rating unit tests to `tests/model-store-test.c` (known families,
  q8_0 vs f16 vs q4_k, helpers, unknown files)
- [x] 1.3 Fix `check-model-store` custom target to pass its scratch
  `PC_MODELS_DIR` environment

## 2. Models table UI

- [x] 2.1 Add **Speed / Quality** column, row tooltips and header tooltip in
  `src/manager-dialog.cpp`
- [x] 2.2 Add `ModelTableItem` numeric/text comparator and populate Score and
  numeric Size items; use semantic State ranks
- [x] 2.3 Open sorted by Score descending; implement clickable header sorting
  with filter/selection preservation
- [x] 2.4 Add localized strings to `data/locale/en-US.ini`

## 3. Verification and docs

- [x] 3.1 Run `check-model-store`, `check-api`, `check-audio` and
  `openspec validate --all --strict`
- [x] 3.2 Build and install the plugin, smoke-test default order, Size sorting,
  Speed / Quality toggling and Speakers tab in OBS, then restore scene and
  speaker backups
- [x] 3.3 Update the Models tab screenshot, README model-manager documentation
  and `openspec/specs/model-manager-dialog/spec.md`

## Workflow follow-up

- Recorded after implementation in `openspec/changes/archive/2026-12-17-model-speed-quality/`; run `openspec validate --all --strict --archived` before completion.
