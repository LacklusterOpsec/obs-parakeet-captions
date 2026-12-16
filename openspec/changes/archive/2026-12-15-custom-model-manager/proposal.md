# Proposal

## Why

The native properties pane is good at simple fields but poor at the model
manager: 82 catalogue entries in one dropdown, buttons stacked vertically, and
progress that only changes when the user presses Refresh (native properties have
no timer). The same pane is also a cramped place for speaker rename/merge (two
combos and a text field).

A custom Qt dialog for those two things — models and speakers — while the rest
of the settings stay native gives the best of both: themed, accessible,
update-proof fields where they suffice, and a real table with live progress
where they do not.

## What Changes

- Add an **Open model manager…** button to the filter properties that opens a
  Qt dialog with two tabs:
  - **Models**: a table of the catalogue (name, family, size, licence, local
    state), a filter box, live progress (transferred/total, percentage, bar)
    ticking while a transfer runs, and Download / Cancel / Use in one row.
  - **Speakers**: enrolled voices with sample count and last score, inline
    rename, and merge selected into another.
- Replace the native **Model manager** group and the native speaker
  rename/merge controls with that button; the rest of the pane is unchanged.
- Ship the already-edited hint under **Model (.gguf)** explaining that a local
  file or the model manager can be used.
- The dialog writes the same `model_path` setting and calls the same worker bank
  API; no new persistence.

## Capabilities

### New Capabilities
- `model-manager-dialog`: the Qt Models tab — table, filter, live progress, row
  actions, applying a model
- `speaker-manager-dialog`: the Qt Speakers tab — list, inline rename, merge,
  live refresh

### Modified Capabilities
- `settings-panel`: the Model manager and speaker-rename controls move out of
  the native pane into the dialog button; the Model (.gguf) hint
- `speaker-labels`: rename/merge are offered in the dialog rather than in the
  native properties
- `model-catalog`: download progress SHALL tick while the dialog is open, without
  a manual refresh

## Impact

- Build: links Qt 6.11.1 (from the obs-deps Qt tree already in `.deps`) and
  `obs-frontend-api` (present in `deps`); the plugin stops being Qt-free.
- New UI module (dialog) plus a timer for progress; filter lifetime must guard
  against the dialog outliving it.
- OBS theme styling via the standard `class` properties; the dialog is opened
  from the native button and is a child of OBS's main window.
