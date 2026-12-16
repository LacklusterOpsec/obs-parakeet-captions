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

Speaker labels SHALL identify a voice by its audio embedding for the whole
session, so a label follows the person even when the model renumbers speaker
indices between calls or after a stream restart.

#### Scenario: Speaker returns later
- **WHEN** a speaker who talked earlier speaks again after other speakers
- **THEN** the same label is used for them

#### Scenario: The model renumbers a voice
- **WHEN** the model assigns a new speaker index to a voice already seen in the
  session
- **THEN** the caption keeps the voice's existing label instead of gaining a new
  one

#### Scenario: Session restart
- **WHEN** the filter is restarted with the same speaker encoder
- **THEN** enrolled voices and their labels are reused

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

### Requirement: Identity comes from the speaker encoder

When a speaker encoder is available (an explicit `speaker_path`, or the ASR
bundle's `voice` component), the plugin SHALL embed each attributed utterance
and match it against a per-filter bank of speaker centroids before labelling it.

#### Scenario: First sight of a voice
- **WHEN** an utterance's embedding matches no enrolled speaker above the
  threshold
- **THEN** it is enrolled under a new label and that label is used

#### Scenario: Known voice
- **WHEN** the embedding matches an enrolled speaker
- **THEN** that speaker's label is used and the centroid is updated

### Requirement: Matching is tunable and observable

The similarity threshold SHALL be a property, and the plugin MUST report the
similarity it decided on so a user can tune it.

#### Scenario: Two voices merge
- **WHEN** two different people are labelled as one speaker
- **THEN** raising the threshold separates them and the reported score explains
  why they had matched

#### Scenario: One voice splits
- **WHEN** one person is enrolled twice
- **THEN** lowering the threshold joins them on the next utterance

### Requirement: Identity degrades to indices honestly

Without a speaker encoder, or when embedding fails for an utterance, labels
SHALL fall back to the diarization index mapping, and the status MUST say that
identity is unavailable.

#### Scenario: No encoder configured
- **WHEN** labels are enabled and no `voice` component or `speaker_path` exists
- **THEN** captions stay labelled by index and the status reports index mode

### Requirement: Enrolled identities are persisted safely

Enrolled voices SHALL persist in the plugin configuration, tagged with the
encoder that produced them; a different encoder MUST NOT reuse them.

#### Scenario: Encoder changed
- **WHEN** the saved identities were produced by a different encoder family
- **THEN** the bank starts empty, the old identities are not applied, and the
  change is reported

#### Scenario: Same encoder after a restart
- **WHEN** the filter restarts with the same encoder
- **THEN** previously enrolled voices keep their labels

### Requirement: Enrolled speakers can be renamed

When speaker identity is active, the speaker manager opened from the filter
properties SHALL list the enrolled speakers and allow renaming one, and
subsequent caption lines MUST use the new name.

#### Scenario: Rename during a session
- **WHEN** the user renames a speaker while captions are running
- **THEN** later lines from that voice are prefixed with the new name

#### Scenario: Rename persists
- **WHEN** the filter is restarted with the same encoder
- **THEN** the renamed speaker is still listed under the new name

### Requirement: Duplicate speakers can be merged

The speaker manager SHALL allow merging one speaker into another, and the result
MUST behave as a single speaker from then on.

#### Scenario: One person enrolled twice
- **WHEN** two entries turn out to be the same voice and the user merges them
- **THEN** one entry remains, its centroid combines both, and later lines use
  the surviving name

#### Scenario: Merging frees a slot
- **WHEN** the bank is at its speaker cap and two entries are merged
- **THEN** a new voice can be enrolled again

### Requirement: Renaming does not rewrite history

A rename or merge SHALL NOT alter caption text already published or SRT cues
already written.

#### Scenario: Existing cues keep their text
- **WHEN** a speaker is renamed after a line was captioned and exported
- **THEN** that cue still contains the text it had when it was written
