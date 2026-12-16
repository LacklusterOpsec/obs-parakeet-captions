# Spec Delta

## Purpose

Progress in the model manager window ticks on its own instead of waiting for a
manual refresh.

## MODIFIED Requirements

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
