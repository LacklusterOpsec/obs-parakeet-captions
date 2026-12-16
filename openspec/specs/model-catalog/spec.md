# model-catalog Specification

## Purpose

Letting a user obtain a model from inside OBS, with the size and integrity of
the download stated up front, instead of hunting a repository and pasting paths.

## Requirements

### Requirement: Published models are discoverable

The plugin SHALL list the models published in `mudler/parakeet-cpp-gguf` with
their file names and sizes, including quantisations of the same model.

#### Scenario: Catalogue shown
- **WHEN** the user opens the model settings
- **THEN** available models are listed with size and licence, and the already
  downloaded ones are marked

#### Scenario: Catalogue unavailable
- **WHEN** the network or the catalogue endpoint is unavailable
- **THEN** the list reports the failure and locally downloaded models remain
  selectable

### Requirement: Downloads are explicit and measured

A download SHALL start only on an explicit user action, and the size SHALL be
shown before it starts.

#### Scenario: Before downloading
- **WHEN** the user selects a model that is not present locally
- **THEN** the size is shown and nothing is transferred until the user confirms

#### Scenario: First use without a model
- **WHEN** no model is configured and captions are requested
- **THEN** the filter reports that a model is required rather than guessing or
  downloading silently

### Requirement: Downloads are resumable and verifiable

The downloader SHALL support resuming a partial file and SHALL verify the
finished file against the SHA-256 published in the Hugging Face metadata, and
MUST reject a file that does not match.

#### Scenario: Interrupted transfer
- **WHEN** a download is interrupted and retried
- **THEN** it continues from the existing partial file rather than starting over

#### Scenario: Corrupted file
- **WHEN** the downloaded bytes do not match the published digest
- **THEN** the file is quarantined or deleted, the model is not selectable, and
  the failure is reported

### Requirement: Progress is visible and cancellable

A running download SHALL report progress continuously while the model manager
window is open and SHALL be cancellable, and cancelling MUST leave the partial
file in a resumable state.

#### Scenario: Large download
- **WHEN** a multi-hundred-megabyte model is downloading
- **THEN** the model manager shows transferred and total bytes with a percentage
  and a progress bar, and a cancel action is available

#### Scenario: Live progress
- **WHEN** the model manager window stays open during a transfer
- **THEN** the displayed values advance without the user refreshing anything

#### Scenario: Cancel
- **WHEN** the user cancels
- **THEN** the transfer stops, partial data is kept for resume, and the plugin
  keeps running

### Requirement: Downloads do not disturb captions

A download SHALL NOT run on the audio thread or block OBS, and a failure MUST NOT
stop an active caption session.

#### Scenario: Download while streaming
- **WHEN** a model is downloading while another model is transcribing
- **THEN** captions continue unaffected

### Requirement: Files live in a predictable place

Downloaded models SHALL be stored in a per-user directory owned by the plugin,
and the path SHALL be shown to the user.

#### Scenario: Default location
- **WHEN** a model is downloaded
- **THEN** it is stored under the plugin's configuration directory and that path
  is displayed with the model

#### Scenario: Existing local file
- **WHEN** a model file already exists at the destination with a matching digest
- **THEN** it is reused without downloading again

### Requirement: Licences travel with the models

The catalogue SHALL show the licence and attribution for each model, and MUST NOT
bundle weights in the plugin package.

#### Scenario: Model selection
- **WHEN** a model is listed or selected
- **THEN** its licence is visible next to it, and the package contains no weights
