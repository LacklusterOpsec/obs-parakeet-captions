# caption-capture Specification

## Purpose

Tapping a live OBS source's audio for speech recognition without changing what
the stream or recording hears, and without letting transcription work stall
audio delivery.

## Requirements

### Requirement: Filter attaches to any OBS source

The plugin SHALL provide an audio filter that can be added to any OBS source
that produces audio, including media, capture, browser, and scene sources.

#### Scenario: Filter on a media source
- **WHEN** the user adds `Parakeet Captions` to a media source that is playing
- **THEN** the filter becomes active and processes that source's audio

#### Scenario: Filter on a microphone source
- **WHEN** the user adds the filter to an audio input capture source
- **THEN** that microphone's audio is the audio supplied for transcription

### Requirement: Audio passes through unmodified

The filter SHALL deliver audio to the source's mix unchanged: samples, channel
count, and timing MUST be identical to what the source produced.

#### Scenario: Bit-exact pass-through
- **WHEN** a known signal is played through a source carrying the filter
- **THEN** the filter's output samples are identical to its input samples

#### Scenario: Channel layout preserved
- **WHEN** a stereo source carries the filter
- **THEN** both channels reach the mix with their original values

### Requirement: Audio thread never blocks on transcription

The filter SHALL copy audio into a bounded buffer and return immediately; slow
or unavailable transcription MUST NOT stall, drop, or reorder OBS audio.

#### Scenario: Transcriber slower than real time
- **WHEN** transcription cannot keep up with incoming audio
- **THEN** the filter keeps passing audio and stops accepting frames into its own
  buffer once it is full, instead of waiting or blocking

#### Scenario: Transcriber unavailable
- **WHEN** no model is loaded or the shared library failed to load
- **THEN** audio still passes through unchanged and no error is raised on the
  audio thread

### Requirement: Instances are independent

Multiple filters MAY exist at once; each SHALL keep its own buffer, model
session, and caption stream, and disabling or removing one MUST NOT affect
another.

#### Scenario: Two sources captioned at once
- **WHEN** the filter is added to two different sources
- **THEN** each produces its own captions and stopping one leaves the other
  running

#### Scenario: Filter disabled mid-stream
- **WHEN** the user unchecks the filter
- **THEN** audio continues and its caption stream stops updating

### Requirement: Filter lifecycle is safe

Enabling, disabling, reconfiguring, and removing the filter SHALL NOT crash OBS,
leak its worker thread, or leave the shared library mapped after OBS exits.

#### Scenario: Remove while processing
- **WHEN** the user removes the filter during active transcription
- **THEN** the worker stops, resources are released, and OBS keeps running

#### Scenario: OBS exits with the filter active
- **WHEN** OBS is closed while a filter is transcribing
- **THEN** the process exits cleanly with no fault and the library is unloaded
