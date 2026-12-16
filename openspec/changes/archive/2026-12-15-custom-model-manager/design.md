# Design

## Context

- The plugin is a native filter with a declarative `obs_properties_t` pane. It
  does not link Qt or the frontend API today (99 KB, Qt-free).
- OBS 33.0.3 ships Qt 6.11.1; the matching Qt dev tree (headers, libs,
  `lib/cmake/Qt6`) is in `.deps/obs-studio-33.0.3/.deps/obs-deps-qt6-2026-10-23-x64`
  and `obs-frontend-api` (DLL + CMake config) is in `deps`. The template has
  `ENABLE_QT` off only because nothing needed it yet.
- `obs_properties_t` cannot host arbitrary widgets; the supported pattern is a
  button whose callback builds a `QDialog` parented to
  `obs_frontend_get_main_window()`.
- Model catalogue, downloader and speaker bank already have C APIs
  (`pc_models_*`, `pc_worker_speaker_*`) with their own locking; the pane
  already opens a download with these.

## Goals / Non-Goals

**Goals**: a proper Models table with live progress and a Speakers tab for
rename/merge, keeping all other settings native; no regression to the native
pane's buttons or status.

**Non-Goals**: replacing the whole properties pane, custom drawing/docks,
shipping Qt DLLs (OBS already has them), changing the catalogue or bank
semantics.

## Decisions

### One dialog, two tabs

A single `QDialog` opened by "Open model manager…" with **Models** and
**Speakers** tabs. One entry point and one lifetime keeps the pane simple and
matches the two things that need a richer surface.

### Link the deps Qt and frontend API

Use `find_package(Qt6 6.11 COMPONENTS Widgets Core)` against the obs-deps Qt
tree (via the template's Qt support, `ENABLE_QT ON`), and link
`obs-frontend-api` for `obs_frontend_get_main_window()`. The dialog is parented
to OBS's main window and styled with the properties OBS uses
(`class` = `text-warning`/`text-danger` no longer needed; rows use theme
palette). Build-time pin is the same as the plugin's OBS pin (33.0.3).

### The dialog reads state through existing APIs, refreshed by a QTimer

A 250 ms `QTimer` on the UI thread polls `pc_models_active()` progress and
`pc_worker_speaker_*`; no worker threads are added and no signals cross threads.
The download runs on its existing WinHTTP worker, so the dialog only reads
numbers and states.

### Lifetime is guarded by QObject connections and a filter token

The dialog holds the filter pointer and a `QPointer`-style guard: the filter
registers the dialog and clears it in its destroy path; the dialog's
`destroyed` signal clears the filter's pointer. Any model list or rename/merge
call happens only on the UI thread, the same thread that owns the worker bank
lock.

### Use applies through the existing setting

"Use selected model" sets `model_path` in the filter's `obs_data_t` and calls
`obs_source_update`, exactly what the native button does. The dialog stays
open; the native pane shows the new path next time it is opened.

### Native pane loses the list and the speaker combos

The Model manager group becomes a short text row (downloaded/current state) and
the button; the speaker rename/merge controls are removed from the Speaker
labels group and live in the dialog. Everything else (paths, VAD, groups,
sliders, status rows) is unchanged, and the Model (.gguf) hint is added.

## Risks / Trade-offs

- **Qt ABI** → pinned to OBS 33.0.3's Qt 6.11.1 from deps; rebuilding the
  plugin is required for any other OBS/Qt combination, documented in README.
- **Plugin weight** → links Qt6Widgets/Core and obs-frontend-api; DLL grows
  from ~100 KB to a few hundred KB; the DLLs themselves are OBS's.
- **Lifetime** → dialog outliving filter is handled by the guard; tested by
  opening the dialog and removing the filter.
- **Headless/UIA testing** → custom widgets are less accessible to UIA than
  native properties; verification uses screenshots plus the log, as before.
- **Timer cost** → 250 ms poll of a handful of fields is negligible; paused
  when the dialog is hidden.

## Migration Plan

Additive UI: settings keys and persistence do not change; existing scenes load
unchanged. Reverting the change restores the native Model manager group.
