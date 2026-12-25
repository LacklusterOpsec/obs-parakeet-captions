# Spec Delta

## ADDED Requirements

### Requirement: Runtime exposes compute-device selection

The vendored runtime SHALL expose stable C entry points for enumerating devices
(type, name, description), validating and selecting a device, reporting the
last device error, and reporting the active device. Switching SHALL reset the
process-global backend and MUST only be performed while no Parakeet model or
worker is alive. Unknown device names MUST be rejected with an error and leave
the previous selection unchanged. All three runtime variants (`cuda12.9`,
`cuda13.5`, `vulkan`) SHALL include this API and retain the CPU fallback.

#### Scenario: Device enumeration
- **WHEN** a built runtime DLL is loaded
- **THEN** the device API lists each GPU (for example `CUDA0`,
  `Vulkan0`, `Vulkan1`) with description and type, plus the `CPU` device

#### Scenario: Selecting a device
- **WHEN** the device API selects `CUDA0`, `Vulkan0`, `Vulkan1` or `cpu` before
  a model loads
- **THEN** the next model load uses that device and the active-device query
  reports it

#### Scenario: Invalid device
- **WHEN** the device API is asked for an unknown device name
- **THEN** selection returns failure, the error names the unknown device, and
  the previous device setting is left unchanged

#### Scenario: Deferred switch beside another worker
- **WHEN** the user changes the device while another Parakeet worker is alive
- **THEN** the runtime backend is not reset; the saved setting applies on the
  next OBS start

#### Scenario: CPU fallback remains available
- **WHEN** no GPU is usable or CPU is selected
- **THEN** models still load and transcribe on CPU, with the limitation that
  CPU is not fast enough for live captions
