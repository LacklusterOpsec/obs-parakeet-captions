# speaker-labels Specification

## Purpose

Telling viewers who is speaking on multi-speaker material, using the model's
speaker attribution, without letting uncertain attribution masquerade as fact.

## Requirements

### Requirement: Committed lines carry a speaker label

When speaker labels are enabled and the model reports speakers, each committed
caption line SHALL be presented with a stable speaker label.

#### Scenario: Two speakers
- **WHEN** consecutive utterances are attributed to different speakers
- **THEN** each caption line is prefixed with its speaker label

#### Scenario: Same speaker continues
- **WHEN** consecutive utterances belong to the same speaker and are close in
  time
- **THEN** they are presented as one grouped block rather than repeating the
  label on every line

### Requirement: Labels are stable within a session

Speaker labels SHALL map model speaker indices to display names consistently for
the whole session, so the same voice keeps the same label until the filter is
restarted.

#### Scenario: Speaker returns later
- **WHEN** a speaker who talked earlier speaks again after other speakers
- **THEN** the same label is used for them

#### Scenario: Session restart
- **WHEN** the filter is restarted
- **THEN** numbering may restart; the plugin makes no cross-session identity claim

### Requirement: Two attribution paths

Segmented mode SHALL attribute speakers per segment; streaming mode SHALL use
speaker-attributed streaming ASR so labels appear while a multi-speaker
conversation is still being transcribed.

#### Scenario: Segmented attribution
- **WHEN** labels are enabled with a non-streaming ASR model
- **THEN** each finished segment is transcribed and diarized together

#### Scenario: Streaming attribution
- **WHEN** labels are enabled with a streaming model and a diarization model
- **THEN** words are committed with speaker indices as diarization advances

### Requirement: Attribution degrades honestly

When no diarization model is configured, the model reports a single speaker, or
attribution fails, the plugin SHALL still show captions — without inventing
labels — and SHALL report why labels are absent.

#### Scenario: No diarization model
- **WHEN** labels are enabled but no diarization model is available
- **THEN** captions continue without labels and the status explains it

#### Scenario: Single speaker material
- **WHEN** the model attributes everything to one speaker
- **THEN** captions are shown without a redundant label

### Requirement: Latency is a documented trade-off

Enabling labels SHALL expose the diarization latency mode, and the plugin MUST
state the latency it adds so a live caption can be tuned for freshness.

#### Scenario: Choosing a latency mode
- **WHEN** the user selects a faster diarization mode
- **THEN** labels update sooner at the cost of attribution accuracy, and the
  choice is reported in the status

### Requirement: Labels do not corrupt the transcript

Speaker labels SHALL be presentation, not content: the SRT export and any stored
transcript MUST be able to represent the same text with or without the prefix.

#### Scenario: Export with labels
- **WHEN** labels are enabled and an SRT file is configured
- **THEN** each cue contains the speaker label and its text, and disabling labels
  later does not alter previously written cues
