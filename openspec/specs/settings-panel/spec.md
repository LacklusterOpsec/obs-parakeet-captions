# settings-panel Specification

## Purpose

The filter's properties pane is the only place a user configures the plugin and
confirms it is working; it should read as a structured form, not a flat dump.

## Requirements

### Requirement: Related settings are grouped

The properties SHALL be presented in titled groups by purpose: model, captions,
speaker labels, subtitles and status, plus a control that opens the model
manager window.

#### Scenario: Opening the pane
- **WHEN** the user opens the filter properties
- **THEN** each setting appears under a titled group rather than in one flat
  list, and a group's controls do not visually run into the next group's

### Requirement: Speaker-label settings are conditional

The diarization model, speaker encoder, match threshold and label latency SHALL
be enabled only while speaker labels are enabled, and SHALL read as optional.

#### Scenario: Labels off
- **WHEN** "Speaker labels" is unchecked
- **THEN** the four label-related controls are disabled and their labels say
  they are optional

#### Scenario: Labels on
- **WHEN** "Speaker labels" is checked
- **THEN** the four controls become editable without reopening the pane

### Requirement: Ranges are stated

Sliders SHALL state their range in the label.

#### Scenario: Reading a slider
- **WHEN** the user looks at caption lines, line length, match threshold or SRT
  offset
- **THEN** the label names its minimum and maximum

### Requirement: Optional inputs are marked

Paths that may be left empty SHALL say so in the label and state what happens
when blank.

#### Scenario: Bundled runtime
- **WHEN** the parakeet.dll field is empty
- **THEN** its label states that the bundled runtime is used

#### Scenario: VAD blank
- **WHEN** the VAD model field is empty
- **THEN** the label says the bundle's VAD component is used if present,
  otherwise the energy gate

#### Scenario: Subtitles blank
- **WHEN** the SRT field is empty
- **THEN** the label says no subtitle file is written

#### Scenario: Model hint
- **WHEN** the user looks at the Model (.gguf) field
- **THEN** a hint states that a local .gguf file can be pointed at there, or a
  model downloaded in the model manager window and applied from it

### Requirement: Status is legible and free of internals

The status area SHALL present capture state, worker mode, worker status and
download state as labelled rows ("Capture:", "Mode:", "Status:", "Download:"),
SHALL show download progress while a transfer runs, and MUST NOT display
internal version numbers such as an ABI version.

#### Scenario: Capturing
- **WHEN** the filter is attached and the worker is running
- **THEN** the Capture row shows a filled indicator and the source name

#### Scenario: Not capturing
- **WHEN** the worker is not running
- **THEN** the Capture row shows an empty indicator and "Inactive"

#### Scenario: Mode is named
- **WHEN** the worker is running
- **THEN** the Mode row names the streaming or segmented mode, including VAD
  and labels when active

#### Scenario: Downloading
- **WHEN** a model transfer is in progress
- **THEN** the Download row shows transferred and total size with a percentage

#### Scenario: Internal version
- **WHEN** the status shows the worker state
- **THEN** no ABI number appears in the pane; it is written to the OBS log

### Requirement: Actions are enabled only when they apply

Download, cancel and "use selected" SHALL be enabled only when their
preconditions hold, across the selection and transfer states.

#### Scenario: Nothing downloading
- **WHEN** no transfer is running
- **THEN** Cancel download is disabled

#### Scenario: Selected model absent
- **WHEN** the selected catalogue entry is not on disk
- **THEN** "Use selected model" is disabled

#### Scenario: Downloaded entry selected
- **WHEN** the selected catalogue entry is already on disk
- **THEN** Download is disabled and "Use selected model" is enabled

#### Scenario: Absent entry selected
- **WHEN** the selected entry is not on disk and no transfer is running
- **THEN** Download is enabled, and Cancel and Use are disabled

#### Scenario: Transfer running
- **WHEN** a download is in progress
- **THEN** Cancel is enabled, Download is disabled and Use remains disabled

#### Scenario: Cancelled
- **WHEN** a transfer is cancelled
- **THEN** Cancel is disabled, Download is enabled again (resume), and Use
  stays disabled until the file is complete

### Requirement: Colour indicates severity

Idle, running, done and cancelled states SHALL use the default text colour, and
warning or error colour SHALL be reserved for failures and worker errors.

#### Scenario: Idle
- **WHEN** no download is running
- **THEN** the Download row reads "Idle" in the default colour

#### Scenario: Failure
- **WHEN** a download fails
- **THEN** the Download row uses error colour and includes the reason

### Requirement: Compute device is selectable per filter

The **Model** group SHALL include a **Compute device** dropdown listing
`Auto (first GPU)`, every GPU the loaded runtime reports, and
`CPU (slow fallback, not for live captions)` last. The choice SHALL persist in
the `device` setting. An **Active device** row SHALL show the device the worker
actually loaded. Changing the device SHALL restart this filter's worker when no
other Parakeet filter is active; otherwise it SHALL wait for the next OBS
start.

#### Scenario: GPU list matches the runtime
- **WHEN** the pane opens with the CUDA runtime
- **THEN** the dropdown lists `Auto (first GPU)`, `CUDA0 — <description>`, and
  `CPU (slow fallback, not for live captions)` last

#### Scenario: Multi-GPU Vulkan list
- **WHEN** the pane opens with the Vulkan runtime on an NVIDIA + Intel system
- **THEN** the dropdown lists `Auto (first GPU)`, `Vulkan0 — …`,
  `Vulkan1 — …`, and `CPU (slow fallback, not for live captions)` last

#### Scenario: Active device is reported
- **WHEN** the worker has loaded the model
- **THEN** the Active device row names the loaded device (`CUDA0`, `Vulkan0`,
  `Vulkan1`, …) or shows `-` before load, and an open pane refreshes the row
  automatically when a worker restart finishes

#### Scenario: CPU warning
- **WHEN** CPU is selected or active
- **THEN** the hint and Active device row use warning colour and state that the
  CPU fallback is not fast enough for live captions

#### Scenario: Switching device
- **WHEN** the user selects another device and no other Parakeet filter is
  active
- **THEN** this filter's worker restarts on that device and the OBS log records
  `device=…`

#### Scenario: Another Parakeet filter is active
- **WHEN** the user changes the device while another Parakeet filter holds the
  runtime
- **THEN** the setting is saved and applied after OBS restarts

#### Scenario: Saved device is unknown to the current runtime
- **WHEN** the saved `device` value is not reported by the loaded runtime
- **THEN** the dropdown still shows that value as selected rather than silently
  switching to Auto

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
