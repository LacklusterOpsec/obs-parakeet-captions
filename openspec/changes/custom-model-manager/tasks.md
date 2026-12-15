# Tasks

## 1. Build and linkage

- [ ] 1.1 Enable Qt for the plugin against the obs-deps Qt 6.11.1 tree and link
  `obs-frontend-api`; verify the empty plugin still loads in OBS 33.0.3
- [ ] 1.2 Verify the Qt DLLs are resolved from OBS's own `bin\64bit` at load
  time (no Qt DLLs shipped)

## 2. Dialog shell

- [ ] 2.1 Add a Qt dialog class with a `QTabWidget` ("Models", "Speakers"),
  parented to `obs_frontend_get_main_window()`, opened from a new
  "Open model manager…" button via `obs_property_button_clicked`
- [ ] 2.2 Add a lifetime guard so destroying the filter closes the dialog, and
  destroying the dialog clears the filter's pointer; verify by removing the
  filter while the dialog is open
- [ ] 2.3 Add a 250 ms `QTimer` that refreshes both tabs, paused while hidden

## 3. Models tab

- [ ] 3.1 Build a table model over the cached catalogue with columns name,
  family, size, licence and local state, plus a filter box; verify filtering
- [ ] 3.2 Add Download / Cancel / Use in one row, enabled by row state, and wire
  them to `pc_models_download`, `pc_models_cancel` and the `model_path` setting
  with `obs_source_update`
- [ ] 3.3 Show live progress (transferred/total, percentage, bar) for the running
  transfer and update it from the timer; verify during a real download
- [ ] 3.4 Show the catalogue-unavailable message and still list local files when
  the catalogue failed

## 4. Speakers tab

- [ ] 4.1 List enrolled voices with name, samples and last score; refresh as new
  voices are enrolled while the tab is open
- [ ] 4.2 Add inline rename applying to later lines, and merge of one voice into
  another, using the worker bank API
- [ ] 4.3 Verify rename and merge persist and do not rewrite existing caption
  text or SRT cues

## 5. Native pane changes

- [ ] 5.1 Replace the native Model manager list and buttons with a state summary
  and the "Open model manager…" button
- [ ] 5.2 Remove the native speaker rename/merge controls from the Speaker
  labels group
- [ ] 5.3 Ship the Model (.gguf) hint that a local file or the model manager can
  be used

## 6. Verification and docs

- [ ] 6.1 Verify the whole flow in OBS: open dialog, filter, download with live
  progress, cancel, resume, use a model, rename and merge a speaker
- [ ] 6.2 Verify a download keeps running and captions keep advancing while the
  dialog is open
- [ ] 6.3 Update the README (Qt requirement for building, dialog, native pane
  changes)

## Workflow follow-up

- Run `openspec validate --strict` before archiving.
