# caption-transcription Specification

## Purpose

Turning tapped audio into text inside the plugin process, using parakeet.cpp
models directly, with a mode that emits words while the speaker is still talking
and a fallback that works with every supported model.

## Requirements

### Requirement: Model loads in-process

The plugin SHALL load a configured GGUF model through the parakeet.cpp shared
library inside OBS, with no helper process and no network service.

#### Scenario: Model loaded from the configured path
- **WHEN** the user sets a valid GGUF model path and the library path
- **THEN** the filter reports the model as loaded and transcribes audio without
  starting any external process

#### Scenario: Bundle model component selected
- **WHEN** the configured model is a bundle and a component is specified
- **THEN** only that component is loaded and used for transcription

### Requirement: Streaming mode emits words before utterance end

When the loaded model is cache-aware streaming, the plugin SHALL display
newly finalized words while the speaker continues talking, and SHALL end a
caption line at the model's end-of-utterance event.

#### Scenario: Words appear mid-utterance
- **WHEN** a speaker talks continuously with a streaming model active
- **THEN** caption text grows before the speaker stops

#### Scenario: Utterance boundary commits a line
- **WHEN** the model reports end of utterance
- **THEN** the accumulated words become a committed caption line

### Requirement: Trailing words are not split away

A commit SHALL include words whose timestamps fall at or before the utterance
boundary, even when the decoder finalizes them after the boundary event.

#### Scenario: Late trailing word
- **WHEN** the boundary fires and its final word is finalized several feeds later
- **THEN** that word is included in the committed line and does not begin the
  next one

#### Scenario: Next utterance starts
- **WHEN** a word past the boundary arrives
- **THEN** the previous line is committed and the new word starts the next line

### Requirement: Segmented mode for non-streaming models

When the loaded model cannot stream, the plugin SHALL fall back to pause-based
segmentation and transcribe one finished segment per caption line.

#### Scenario: Non-streaming model selected
- **WHEN** the user selects a model that is not cache-aware streaming
- **THEN** the plugin still produces captions, using speech pauses as segment
  boundaries

### Requirement: Language selection is honored

The plugin SHALL pass the configured language to the model when the model
supports prompt-conditioned language selection, and MUST ignore it otherwise.

#### Scenario: Multilingual streaming model
- **WHEN** the user sets a supported locale with a prompt-conditioned model
- **THEN** transcription is performed with that language prompt

#### Scenario: Language ignored by monolingual model
- **WHEN** a language is configured for a monolingual model
- **THEN** transcription still succeeds and the setting has no effect

### Requirement: Failures are visible and non-fatal

A missing model, a missing shared library, an unsupported GPU, or a decode error
SHALL leave OBS and the audio path intact, report the problem to the user, and
recover when the settings are corrected.

#### Scenario: Library missing
- **WHEN** the configured shared library path does not exist
- **THEN** the filter stays enabled, audio passes through, and the properties
  dialog shows the load error

#### Scenario: Recovery after fixing settings
- **WHEN** the user corrects the model or library path
- **THEN** the plugin loads it and captioning resumes without restarting OBS
