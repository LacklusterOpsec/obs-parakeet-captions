# Spec Delta

## Purpose

Speaker labels must follow the voice, not the diarization index the model
happens to assign in a given call.

## MODIFIED Requirements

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

## ADDED Requirements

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
