# bundled-runtime Specification

## Purpose

Shipping the plugin with a parakeet runtime that cannot be broken by another
plugin's DLLs, so no caption plugin has to be disabled to use this one.

## Requirements

### Requirement: The runtime is built from a pinned source

The plugin SHALL build parakeet.cpp from a pinned commit recorded in the
repository, so a given plugin version always uses the same runtime source.

#### Scenario: Reproducible build
- **WHEN** the project is configured on a clean machine
- **THEN** the runtime source is the pinned commit and the plugin reports that
  commit in its build metadata

#### Scenario: Offline or local source
- **WHEN** the source has already been fetched or a local checkout is configured
- **THEN** the build uses it without network access

### Requirement: Runtime DLL names cannot collide

The shipped runtime libraries SHALL have base names unique to this plugin, so
another plugin using `ggml.dll` does not affect it.

#### Scenario: Loaded next to obs-localvocal
- **WHEN** OBS loads both this plugin and a plugin shipping `ggml.dll`
- **THEN** the plugin loads its runtime successfully and captions work

#### Scenario: Dependency names verified
- **WHEN** the runtime is built
- **THEN** the plugin's dependency names are checked in the build to contain no
  bare `ggml*.dll` reference

### Requirement: The runtime is found by default

With no explicit library path configured, the plugin SHALL resolve its runtime
from the plugin's own data directory.

#### Scenario: Fresh install
- **WHEN** the plugin is installed from its package and no path is set
- **THEN** it loads the bundled runtime without user configuration

#### Scenario: Explicit override
- **WHEN** the user sets a library path
- **THEN** that path is used, so a locally built runtime can replace the bundled
  one

### Requirement: Runtime identity is reported

The plugin SHALL report which runtime and ABI it loaded, and where it came from.

#### Scenario: Status pane
- **WHEN** the filter loads its model
- **THEN** the status shows the runtime path, ABI version and model name

### Requirement: A missing runtime degrades clearly

If the bundled runtime is absent or unloadable, the plugin SHALL keep OBS and
audio running and report the path it tried.

#### Scenario: Package copied without its runtime
- **WHEN** the plugin starts and the recorded runtime path does not exist
- **THEN** the filter stays enabled, audio passes through, and the status names
  the missing path

### Requirement: The install is self-contained

The release package SHALL contain the plugin, its runtime and its data, and
installing it MUST NOT depend on files owned by other plugins.

#### Scenario: Extract into OBS
- **WHEN** the package is extracted into the OBS installation
- **THEN** the plugin and its runtime directories are complete and no other
  plugin's files are required

### Requirement: Runtime variants are packaged separately and verified

The release process SHALL build and package each GPU runtime variant as its own
zip (CUDA 12.9, CUDA 13.5, Vulkan), SHALL verify the variant's backend before
zipping, and SHALL NOT mix CUDA and Vulkan backend DLLs in one package.

#### Scenario: CUDA variant packaging
- **WHEN** a CUDA runtime variant is packaged
- **THEN** its `pkc_ggml-cuda.dll` fatbin is checked against the portable
  architecture list and the package carries that variant's CUDA runtime DLLs

#### Scenario: Vulkan variant packaging
- **WHEN** the Vulkan runtime variant is packaged
- **THEN** the runtime contains `pkc_ggml-vulkan.dll` and no CUDA runtime/backend
  DLLs, relies on the system Vulkan loader (`vulkan-1.dll`), and the package
  includes `LICENSE`, `THIRD_PARTY_NOTICES.md` and the license texts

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
