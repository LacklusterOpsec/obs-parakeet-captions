# speech-vad Specification

## Purpose

Deciding where speech starts and ends with a speech-detection model rather than
a loudness threshold, so quiet speakers are not lost and music or noise does not
become a caption.

## Requirements

### Requirement: A VAD model can be selected

The plugin SHALL accept an optional VAD model, either the `vad` component of the
configured bundle or a standalone Silero GGUF, and MUST keep working without one.

#### Scenario: Bundle provides the VAD
- **WHEN** the ASR model is a bundle containing a `vad` component and no separate
  VAD path is set
- **THEN** the plugin uses that component for speech detection

#### Scenario: Standalone VAD model
- **WHEN** the user sets a standalone VAD GGUF path
- **THEN** the plugin loads it and uses it regardless of the ASR model

#### Scenario: No VAD configured
- **WHEN** neither a VAD path nor a bundle VAD component exists
- **THEN** segmentation falls back to the energy gate and captions keep working

### Requirement: Late VAD events still produce correct segments

VAD events SHALL be interpreted as timestamps, not as "now": a reported start or
end may describe audio already delivered, so the plugin MUST retain recent audio
and cut the segment at the reported times.

#### Scenario: Start reported after the fact
- **WHEN** the VAD reports speech starting 0.4 s before the current audio block
- **THEN** the segment begins at that reported time, including the retained audio

#### Scenario: End reported after the fact
- **WHEN** the VAD reports speech ending before the current block
- **THEN** the segment is cut at the reported end, not at the current position

### Requirement: Segment quality gates are applied

A segment SHALL be discarded when the VAD region is shorter than the configured
minimum speech duration, and SHALL be force-cut at the configured maximum.

#### Scenario: Click or cough
- **WHEN** a detected region is shorter than the minimum speech duration
- **THEN** no caption is produced for it

#### Scenario: Continuous speech
- **WHEN** speech continues beyond the configured maximum segment length
- **THEN** the segment is cut at that maximum and captions keep flowing

### Requirement: VAD failures are non-fatal

A missing, unloadable or failing VAD model SHALL NOT interrupt audio or stop
captions; the plugin MUST report the problem and continue with the energy gate.

#### Scenario: VAD model missing
- **WHEN** the configured VAD model cannot be loaded
- **THEN** the status and log report it once and segmentation continues with the
  energy gate

#### Scenario: VAD fails mid-session
- **WHEN** a VAD call returns an error during transcription
- **THEN** the filter keeps running and falls back rather than stalling

### Requirement: VAD latency is visible

The plugin SHALL state that VAD-based segmentation adds detection latency, and
SHALL NOT claim a caption before the VAD has confirmed the region ended.

#### Scenario: Caption appears after the pause
- **WHEN** VAD-driven segmentation is active
- **THEN** a line is committed only after the reported end event, not on the
  first word of the region
