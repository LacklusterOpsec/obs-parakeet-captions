# model-manager-dialog Specification

## Purpose

A dedicated window for browsing, downloading and choosing models, where a list
of dozens of entries and a live transfer can be shown properly.

## Requirements

### Requirement: Model manager opens from the filter

The filter properties SHALL offer a control that opens a model manager window
belonging to the filter, without closing the properties pane.

#### Scenario: Opening
- **WHEN** the user activates "Open model manager…" in the filter properties
- **THEN** a window opens owned by the OBS main window and shows the model list

#### Scenario: Filter goes away
- **WHEN** the filter is destroyed while the window is open
- **THEN** the window closes without touching the destroyed filter

### Requirement: Models are listed as a table

The window SHALL list every catalogue entry with its name, family, size,
licence and local state, and SHALL offer a text filter.

#### Scenario: Browsing
- **WHEN** the user types part of a name in the filter box
- **THEN** only matching models are shown, and clearing the box restores the list

#### Scenario: Local state visible
- **WHEN** a model is present on disk
- **THEN** its row shows it as downloaded, and a partial file as resumable

#### Scenario: Catalogue unavailable
- **WHEN** the catalogue could not be fetched
- **THEN** the window says so and still lists local files

### Requirement: Models expose speed/quality guidance and sorting

The window SHALL show a **Speed / Quality** column with a 0–10 heuristic balance score (the geometric mean of speed and quality, with the breakdown in the row and header tooltips) for known captioning ASR models, show no estimate for helper or unknown files, and open sorted by that score descending. Clicking any column header SHALL sort rows ascending or descending, using numeric ordering for Size and Speed / Quality, while preserving the current selection and text filter.

#### Scenario: Default order
- **WHEN** the Models tab opens with catalogue entries
- **THEN** known ASR models are ordered by descending Speed / Quality balance and helper/unknown files show no estimate at the bottom

#### Scenario: Sort by column
- **WHEN** the user clicks Size, Name, Family, Licence, State or Speed / Quality
- **THEN** rows sort by that column, repeat clicks toggle direction, and the filter and selected model remain applied

### Requirement: Transfers show live progress

While a download is running the window SHALL show transferred and total size,
percentage, a progress bar and a Cancel action, and the values SHALL update
while the window is open without user action.

#### Scenario: Large download
- **WHEN** a multi-hundred-megabyte model is downloading
- **THEN** the row and the progress area advance at least once a second and
  Cancel is available

#### Scenario: Cancel
- **WHEN** the user cancels
- **THEN** the row shows it as resumable, and Download is available again

### Requirement: Actions follow the row state

Per row, Download SHALL be enabled only for an absent entry, Cancel only while a
transfer is running, and Use only for an entry that is on disk.

#### Scenario: Downloaded entry
- **WHEN** the selected row is on disk
- **THEN** Download and Cancel are disabled and Use is enabled

#### Scenario: Absent entry
- **WHEN** the selected row is absent and nothing is downloading
- **THEN** Download is enabled and Use and Cancel are disabled

### Requirement: Using a model applies it

Activating Use SHALL set the filter's model path to the selected file and
restart transcription with it, as the native control did.

#### Scenario: Use downloaded model
- **WHEN** the user presses Use on a downloaded entry
- **THEN** the filter's model path becomes that file and the worker starts with
  it, and the native pane shows the new path when reopened
