# Spec Delta

## ADDED Requirements

### Requirement: Auto prefers a discrete GPU

The **Auto** compute-device option SHALL prefer the first discrete GPU reported by the loaded runtime and SHALL use an integrated GPU only when no discrete GPU is reported. When an integrated GPU is selected or active, the hint and Active device row SHALL warn that a discrete GPU is faster for live captions.

#### Scenario: Auto prefers a discrete GPU
- **WHEN** the runtime reports both a discrete GPU and an integrated GPU
- **THEN** Auto selects the discrete GPU and the Active device row names it

#### Scenario: Auto has only integrated GPUs
- **WHEN** the runtime reports only integrated GPU devices
- **THEN** Auto uses the first integrated GPU and the hint and Active device row warn that an integrated GPU may be slower than a discrete GPU for live captions

#### Scenario: Runtime lacks device enumeration
- **WHEN** the loaded runtime cannot enumerate device types
- **THEN** Auto keeps the previous empty-device selection behavior without an integrated-GPU warning

### Requirement: Default line length favors responsiveness

The default **Max line length** (`max_segment_seconds`) for new filters SHALL be 3 seconds, and existing filters with a saved value MUST keep their saved value.

#### Scenario: New filter default
- **WHEN** the user opens the properties pane for a new filter without a saved line length
- **THEN** the Max line length slider shows 3 seconds and continuous speech rolls over after about 3 seconds

#### Scenario: Saved line length preserved
- **WHEN** an existing filter has a saved `max_segment_seconds` value
- **THEN** its saved value is used instead of the new default
