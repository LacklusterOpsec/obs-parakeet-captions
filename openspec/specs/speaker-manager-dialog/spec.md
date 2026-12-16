# speaker-manager-dialog Specification

## Purpose

A Speakers tab that makes the enrolled voices visible and correctable without a
pair of dropdowns.

## Requirements

### Requirement: Enrolled voices are listed

The Speakers tab SHALL list every voice enrolled in the current session with
its name, sample count and last match score, and SHALL update as new voices are
enrolled while it is open.

#### Scenario: Opening with a bank
- **WHEN** the user opens the Speakers tab with voices already learned
- **THEN** each voice appears with its name, sample count and last score

#### Scenario: New voice while open
- **WHEN** a new voice is enrolled while the tab is open
- **THEN** it appears without reopening the tab

### Requirement: Inline rename

The tab SHALL allow renaming a voice in place, and later caption lines MUST use
the new name.

#### Scenario: Rename
- **WHEN** the user renames a voice and confirms
- **THEN** the list shows the new name and later lines for that voice use it

### Requirement: Merge voices

The tab SHALL allow merging one voice into another, and MUST leave a single
entry that behaves as one voice.

#### Scenario: Merge two entries
- **WHEN** the user selects two voices and merges them
- **THEN** one entry remains with the surviving name and combined samples

### Requirement: Rename and merge keep history

A rename or merge in the tab SHALL NOT change caption text already shown or SRT
cues already written.

#### Scenario: Existing cues
- **WHEN** a voice is renamed after lines were captured
- **THEN** those lines keep the text they had
