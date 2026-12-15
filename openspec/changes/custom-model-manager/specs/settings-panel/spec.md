# Spec Delta

## Purpose

Keep the native pane for simple settings, and point at the model manager window
for the list and downloader that no longer live there.

## MODIFIED Requirements

### Requirement: Related settings are grouped

The properties SHALL be presented in titled groups by purpose: model, captions,
speaker labels, subtitles and status, plus a control that opens the model
manager window.

#### Scenario: Opening the pane
- **WHEN** the user opens the filter properties
- **THEN** each setting appears under a titled group rather than in one flat
  list, and a group's controls do not visually run into the next group's

### Requirement: Optional inputs are marked

Paths that may be left empty SHALL say so in the label and state what happens
when blank.

#### Scenario: Bundled runtime
- **WHEN** the parakeet.dll field is empty
- **THEN** its label states that the bundled runtime is used

#### Scenario: VAD blank
- **WHEN** the VAD model field is empty
- **THEN** the label says the bundle's VAD component is used if present,
  otherwise the energy gate

#### Scenario: Subtitles blank
- **WHEN** the SRT field is empty
- **THEN** the label says no subtitle file is written

#### Scenario: Model hint
- **WHEN** the user looks at the Model (.gguf) field
- **THEN** a hint states that a local .gguf file can be pointed at there, or a
  model downloaded in the model manager window and applied from it
