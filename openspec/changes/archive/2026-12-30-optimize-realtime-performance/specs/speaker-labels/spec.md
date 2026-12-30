# Spec Delta

## MODIFIED Requirements

### Requirement: Committed lines carry a speaker label

When speaker labels are enabled and speaker attribution is available for an utterance, each committed caption line SHALL be presented with a stable speaker label. A line whose attribution has not resolved by commit time MUST NOT be delayed for labels and SHALL remain unlabelled rather than borrowing another speaker's name; later caption/SRT text is never rewritten to add a label.

#### Scenario: Two speakers
- **WHEN** consecutive utterances are attributed to different speakers
- **THEN** each caption line is prefixed with its speaker label

#### Scenario: Same speaker continues
- **WHEN** consecutive utterances belong to the same speaker and are close in time
- **THEN** they are presented as one grouped block rather than repeating the label on every line

#### Scenario: Attribution not ready at commit
- **WHEN** a line reaches its commit point before diarization has resolved its speaker
- **THEN** the line commits without waiting for the label, remains unlabelled, and later lines use the resolved identity without rewriting the earlier caption or SRT cue

### Requirement: Two attribution paths

Streaming mode with labels SHALL keep the cache-aware EOU text stream active and resolve speaker attribution asynchronously instead of replacing EOU streaming with speaker-attributed streaming ASR that delays text commit. Segmented mode SHALL transcribe each finished segment once and attribute speakers without re-transcribing a long context window per segment.

#### Scenario: Streaming attribution
- **WHEN** labels are enabled with a streaming model and a diarization model
- **THEN** words and caption lines keep EOU-streaming cadence while diarization and speaker identity resolve labels asynchronously

#### Scenario: Segmented attribution
- **WHEN** labels are enabled with a non-streaming ASR model
- **THEN** ASR runs on the finished segment only and diarization advances incrementally or over a bounded context instead of re-transcribing up to 15 s of context per segment

### Requirement: Latency is a documented trade-off

Enabling labels SHALL expose the diarization latency mode, and the plugin MUST state in the filter properties pane and documentation that labels add computation and may delay labels and speaker grouping, while streaming text captions keep EOU cadence and lines without resolved attribution commit unlabelled. The latency mode controls diarization input latency and cost, not text transcription cadence.

#### Scenario: Choosing a latency mode
- **WHEN** the user selects a faster diarization mode
- **THEN** labels update sooner at the cost of attribution accuracy, and the choice is reported in the status

#### Scenario: Labels lag warning is visible
- **WHEN** the user opens the Speaker labels group
- **THEN** an info row explains that speaker labels add compute and attribution latency, that streaming text keeps EOU cadence and may commit unlabelled before attribution resolves, and that leaving labels off is fastest

#### Scenario: Segmented label cost is documented
- **WHEN** the user reads the Speaker labels documentation
- **THEN** it states that segmented labels defer speaker labels until the segment is attributed without slowing live EOU text in streaming mode

## ADDED Requirements

### Requirement: Attribution does not block transcription

Diarization updates, speaker embedding, and label matching SHALL NOT block the worker's audio-feed or text-commit path. Slow or failed attribution MUST leave transcription running and report the failure or degraded mode to the user.

#### Scenario: Slow attribution
- **WHEN** diarization or speaker embedding takes longer than the audio-feed interval
- **THEN** audio feeding and caption commits continue, and labels attach to later lines when attribution resolves

#### Scenario: Attribution failure
- **WHEN** diarization or the speaker encoder fails mid-session
- **THEN** captions continue without waiting for labels, the status/log reports why labels are degraded or absent, and existing caption/SRT history is not rewritten
