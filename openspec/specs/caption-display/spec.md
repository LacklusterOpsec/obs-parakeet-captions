# caption-display Specification

## Purpose

Keeping caption text visible in the scene by driving a standard OBS text source,
so font, outline, shadow, background, alignment and DPI handling come from the
text source users already know instead of a custom renderer.

## Requirements

### Requirement: A text source is created on demand

When a filter starts and no caption text source exists, the plugin SHALL create
a `text_gdiplus_v3` source, add it to the current scene, and position it as a
bottom-centre caption strip.

#### Scenario: First activation
- **WHEN** the filter activates and no caption text source exists
- **THEN** a text source named `Parakeet Captions` appears in the current scene,
  styled for captions and placed near the bottom centre

#### Scenario: Scene collection changes
- **WHEN** the scene collection changes and the caption text source is gone
- **THEN** the plugin recreates it on the next activation instead of writing to
  a dangling name

### Requirement: An existing text source can be selected

The filter SHALL write to the text source named in its properties, so a user can
style their own source or share one between filters.

#### Scenario: User-selected source
- **WHEN** the properties name an existing text source
- **THEN** captions are written there and no new source is created

#### Scenario: Selected source is missing
- **WHEN** the named source does not exist
- **THEN** the plugin creates a text source with that name, logs it once, and
  writes captions there

### Requirement: Caption text replaces, never appends

Each update SHALL set the text source's whole caption content, so the display
shows the current rolling set rather than a growing transcript.

#### Scenario: New line committed
- **WHEN** a caption line is committed
- **THEN** the text source shows the committed lines plus the in-progress line,
  with older lines dropped by the configured limits

#### Scenario: Idle clearing
- **WHEN** the configured idle period elapses with no speech
- **THEN** the text source is blanked instead of keeping the last line forever

### Requirement: The in-progress line is visible

While an utterance is still being decoded, its evolving partial text, including the currently open word, SHALL appear below the committed lines and be replaced, not duplicated, when words finalize or the utterance commits.

#### Scenario: Speaking a sentence
- **WHEN** words and open-word text arrive from a streaming model before the utterance ends
- **THEN** the visible partial includes them promptly without waiting for the next word

#### Scenario: Open word finalizes
- **WHEN** the open-word text is replaced by a finalized word entry
- **THEN** the displayed word updates in place and is not duplicated

#### Scenario: Utterance ends
- **WHEN** end of utterance is reached
- **THEN** the partial line becomes a committed line with no repeated words

### Requirement: Capture settings reach the text source

The plugin SHALL apply caption-oriented defaults (word wrap, extents, outline,
font size) only to a source it creates, and MUST NOT overwrite the styling of a
source the user selected.

#### Scenario: Plugin-created source
- **WHEN** the plugin creates the text source
- **THEN** word wrap, extents, outline and font size are set for captions

#### Scenario: User-selected source
- **WHEN** the user selected an existing text source
- **THEN** its font and outline settings are left untouched; only text changes

### Requirement: Cleanup respects ownership

Disabling the filter SHALL clear the text it wrote. Removing the filter MUST NOT
delete a text source the user selected, and MAY leave an auto-created one in
place so the user can style it.

#### Scenario: Filter disabled
- **WHEN** the user unchecks the filter
- **THEN** its caption text is cleared from the text source

#### Scenario: Filter removed
- **WHEN** the user removes the filter
- **THEN** no text source is deleted and OBS keeps running

### Requirement: Captions can be exported with timestamps

The plugin SHALL optionally write an SRT file with one cue per committed line,
using the model's word timestamps and a configurable offset.

#### Scenario: Export enabled
- **WHEN** an SRT path is configured
- **THEN** every committed line is written as a numbered cue with start and end
  times, and the file is rewritten whole so a reader never sees a partial cue

#### Scenario: Recording started after the filter
- **WHEN** the user sets an offset equal to the delay between filter start and
  recording start
- **THEN** cue times match the recorded audio

### Requirement: Publishing caption updates does not stall transcription

The plugin SHALL decouple OBS text-source publishing from the transcription worker so slow, missing, or bursty text-source updates do not block audio feeding or drop the latest caption state. Updates may be coalesced, but the displayed state MUST converge to the latest complete caption text in order.

#### Scenario: Slow or missing text source
- **WHEN** updating the text source is slow or the named source is temporarily unavailable
- **THEN** the worker keeps transcribing and the latest caption text is applied when the source can be updated

#### Scenario: Bursty partial updates
- **WHEN** partial text changes faster than the text source can be updated
- **THEN** intermediate partial states may be skipped, but committed lines are never lost and the final displayed text matches the latest complete caption state
