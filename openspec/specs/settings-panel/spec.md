# settings-panel Specification

## Purpose

The filter's properties pane is the only place a user configures the plugin and
confirms it is working; it should read as a structured form, not a flat dump.

## Requirements

### Requirement: Related settings are grouped

The properties SHALL be presented in titled groups by purpose: model, captions,
speaker labels, subtitles, model manager and status.

#### Scenario: Opening the pane
- **WHEN** the user opens the filter properties
- **THEN** each setting appears under a titled group rather than in one flat
  list, and a group's controls do not visually run into the next group's

### Requirement: Speaker-label settings are conditional

The diarization model, speaker encoder, match threshold and label latency SHALL
be enabled only while speaker labels are enabled, and SHALL read as optional.

#### Scenario: Labels off
- **WHEN** "Speaker labels" is unchecked
- **THEN** the four label-related controls are disabled and their labels say
  they are optional

#### Scenario: Labels on
- **WHEN** "Speaker labels" is checked
- **THEN** the four controls become editable without reopening the pane

### Requirement: Ranges are stated

Sliders SHALL state their range in the label.

#### Scenario: Reading a slider
- **WHEN** the user looks at caption lines, line length, match threshold or SRT
  offset
- **THEN** the label names its minimum and maximum

### Requirement: Optional inputs are marked

Paths that may be left empty SHALL say so in the label.

#### Scenario: Bundled runtime
- **WHEN** the parakeet.dll field is empty
- **THEN** its label states that the bundled runtime is used

### Requirement: Status is legible and free of internals

The status area SHALL report whether captions are being captured from a named
source, SHALL show download progress while a transfer runs, and MUST NOT display
internal version numbers such as an ABI version.

#### Scenario: Capturing
- **WHEN** the filter is attached and the worker is running
- **THEN** the pane shows a filled indicator naming the attached source

#### Scenario: Not capturing
- **WHEN** the worker is not running
- **THEN** the pane shows an empty indicator and "Not capturing"

#### Scenario: Downloading
- **WHEN** a model transfer is in progress
- **THEN** the status shows transferred and total size with a percentage

#### Scenario: Internal version
- **WHEN** the status shows the worker state
- **THEN** no ABI number appears in the pane; it is written to the OBS log

### Requirement: Actions are enabled only when they apply

Download, cancel and "use selected" SHALL be enabled only when their preconditions
hold.

#### Scenario: Nothing downloading
- **WHEN** no transfer is running
- **THEN** Cancel download is disabled

#### Scenario: Selected model absent
- **WHEN** the selected catalogue entry is not on disk
- **THEN** "Use selected model" is disabled
