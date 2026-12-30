# Spec Delta

## MODIFIED Requirements

### Requirement: Streaming mode emits words before utterance end

When the loaded model is cache-aware streaming, the plugin SHALL display evolving partial text while the speaker continues talking, including the currently open word before it is finalized, reconciling open-word text with finalized words without duplication, and SHALL end a caption line at the model's end-of-utterance event.

#### Scenario: Words appear mid-utterance
- **WHEN** a speaker talks continuously with a streaming model active
- **THEN** caption text grows before the speaker stops

#### Scenario: Open word appears before finalization
- **WHEN** the runtime emits token text for the word currently being decoded but that word is not yet in the finalized word list
- **THEN** the in-progress caption shows that open-word text and replaces it without duplication when the finalized word arrives

#### Scenario: Utterance boundary commits a line
- **WHEN** the model reports end of utterance
- **THEN** the accumulated words become a committed caption line

### Requirement: Trailing words are not split away

A commit SHALL occur as soon as an utterance boundary is reported and its trailing word is available, include every word whose timestamp falls at or before the boundary, and MUST NOT wait for a fixed grace interval or for the next utterance's first word.

#### Scenario: Trailing word arrives with the boundary
- **WHEN** the boundary fires with a trailing word whose timestamp is at or before the boundary
- **THEN** that word is included in the committed line immediately, without a fixed delay

#### Scenario: Silence after the boundary
- **WHEN** the speaker stops after an utterance boundary and no next word arrives
- **THEN** the line still commits with its trailing word instead of waiting for the next utterance

#### Scenario: Late trailing word
- **WHEN** the boundary fires and its final word is finalized several feeds later (including an older runtime that only finalizes it when the next word arrives)
- **THEN** that word is included in the committed line and does not begin the next one

#### Scenario: Next utterance starts
- **WHEN** a word past the boundary arrives
- **THEN** the previous line is committed and the new word starts the next line

## ADDED Requirements

### Requirement: Streaming starts without a cold-start stall

After loading a cache-aware streaming model, the plugin SHALL complete one-time stream warm-up before reporting the worker ready for live speech, so the first utterance does not pay the cold-start inference stall. Warm-up failure MUST NOT prevent live captioning from starting.

#### Scenario: First utterance after load
- **WHEN** the worker finishes model load and the user starts speaking immediately
- **THEN** stream warm-up has already completed and the first words appear without a one-time cold-start inference stall

#### Scenario: Warm-up failure
- **WHEN** the synthetic warm-up feed fails
- **THEN** the worker reports the issue and live captioning still starts from a usable stream
