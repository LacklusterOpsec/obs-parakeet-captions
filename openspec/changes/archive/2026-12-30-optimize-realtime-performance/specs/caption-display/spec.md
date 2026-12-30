# Spec Delta

## MODIFIED Requirements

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

## ADDED Requirements

### Requirement: Publishing caption updates does not stall transcription

The plugin SHALL decouple OBS text-source publishing from the transcription worker so slow, missing, or bursty text-source updates do not block audio feeding or drop the latest caption state. Updates may be coalesced, but the displayed state MUST converge to the latest complete caption text in order.

#### Scenario: Slow or missing text source
- **WHEN** updating the text source is slow or the named source is temporarily unavailable
- **THEN** the worker keeps transcribing and the latest caption text is applied when the source can be updated

#### Scenario: Bursty partial updates
- **WHEN** partial text changes faster than the text source can be updated
- **THEN** intermediate partial states may be skipped, but committed lines are never lost and the final displayed text matches the latest complete caption state
