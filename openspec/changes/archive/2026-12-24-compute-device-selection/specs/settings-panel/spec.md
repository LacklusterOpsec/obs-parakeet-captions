# Spec Delta

## ADDED Requirements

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
