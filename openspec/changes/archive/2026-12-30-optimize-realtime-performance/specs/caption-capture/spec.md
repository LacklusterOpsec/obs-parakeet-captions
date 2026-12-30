# Spec Delta

## ADDED Requirements

### Requirement: Worker startup backlog is bounded

After a worker finishes model loading and warm-up, audio buffered during startup SHALL be trimmed to a short recent window of about 0.5 s before live transcription resumes, so stale startup audio is not replayed ahead of current speech.

#### Scenario: Slow model load or warm-up
- **WHEN** model loading or warm-up takes long enough for the source to produce several seconds of audio
- **THEN** transcription resumes from the most recent audio window instead of replaying the whole backlog and trailing several seconds behind live speech

#### Scenario: Short startup
- **WHEN** audio arrives during a normal short model load
- **THEN** the most recent audio window is retained and the audio callback continues passing audio unmodified

### Requirement: Worker wakes promptly on new audio

The worker SHALL wake when new audio becomes available instead of relying on a fixed polling sleep, and the wake-up path MUST NOT allocate, lock, or block in the audio callback.

#### Scenario: Idle to active audio
- **WHEN** the ring buffer transitions from empty to containing new audio
- **THEN** the worker begins resampling and feeding the model promptly without waiting out a fixed polling interval

#### Scenario: Wake-up path unavailable
- **WHEN** the wake-up signal cannot be delivered
- **THEN** audio still passes through unmodified and the worker continues processing audio without blocking the audio callback
