# Spec Delta

## Purpose

Showing caption text inside the OBS canvas directly, so the scene does not need
an external text file, a poll loop, or a second tool to display what was
recognized.

## ADDED Requirements

### Requirement: Captions render as an OBS source

The plugin SHALL provide a source that draws caption text in the scene, usable
in any scene and on any canvas resolution.

#### Scenario: Source added to a scene
- **WHEN** the user adds `Parakeet Captions Display` to a scene
- **THEN** the most recent caption text is drawn in the program output

#### Scenario: Scene resolution changes
- **WHEN** the canvas size or scaling changes
- **THEN** the caption text is positioned and scaled consistently

### Requirement: The strip rolls

The displayed text SHALL be limited to the configured number of lines and age,
so it behaves as a live strip rather than a growing transcript.

#### Scenario: Line limit
- **WHEN** more lines are produced than the configured maximum
- **THEN** the oldest lines are removed and the newest remain visible

#### Scenario: Age expiry
- **WHEN** a caption line is older than the configured duration
- **THEN** it is removed from the display

### Requirement: In-progress text is visible

While an utterance is still being decoded, its partial text SHALL appear below
the committed lines and SHALL be replaced by the committed line when the
utterance ends.

#### Scenario: Speaking a sentence
- **WHEN** words are finalized but the utterance has not ended
- **THEN** those words appear as a trailing, not-yet-committed line

#### Scenario: Utterance ends
- **WHEN** end of utterance is reached
- **THEN** the partial line becomes a committed line with no duplicated words

### Requirement: Presentation is configurable

Font, size, color, outline, alignment, background, and position SHALL be
configurable with the properties provided by the plugin source, and the settings
MUST persist in the scene collection.

#### Scenario: Style changes take effect live
- **WHEN** the user changes font size or color in the source properties
- **THEN** the next rendered frame uses the new style without restarting OBS

#### Scenario: Settings survive restart
- **WHEN** OBS is restarted after styling the caption source
- **THEN** the same styling is applied

### Requirement: Multiple caption streams can be displayed

When more than one filter is running, the display source SHALL show the stream
selected by its properties, identified by the filtering instance.

#### Scenario: Two filters, two displays
- **WHEN** two filters are configured and two display sources select them
- **THEN** each display shows only its selected stream

### Requirement: Captions align with the recording

Caption timestamps SHALL be relative to the moment the filter started, and the
display SHALL apply a configurable offset so captions line up when recording
started later.

#### Scenario: Recording started after the filter
- **WHEN** the user sets an offset equal to the delay between filter start and
  recording start
- **THEN** caption timing matches the recorded audio
