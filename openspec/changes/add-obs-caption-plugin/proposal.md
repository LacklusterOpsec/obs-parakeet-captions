# Proposal

## Why

Live captions for OBS currently depend on a VST2 tap plus a separate Python
process talking to it over TCP. That works, but it is three moving parts, an
audio detour through a socket, and a text file for OBS to poll. The VST route
exists only because it avoided building against the OBS SDK, and the cost of
that shortcut is now visible: no real properties UI, an ambiguous plugin entry,
an audio path we do not control, and no way to render captions without a
file-writing hop.

Building the same capability as a native OBS plugin removes the bridge, the
socket, and the VST indirection, and makes caption rendering a first-class part
of the plugin. parakeet.cpp's C API is stable (ABI 11) and already validated
from this machine, including cache-aware streaming with `<EOU>` events.

## What Changes

- **BREAKING** The caption pipeline moves from a Python process + VST2 DLL into
  a native OBS plugin (C/C++, libobs, Windows x64) in a new repository.
- New OBS **audio filter** `Parakeet Captions` applicable to any source; it
  never alters audio.
- **Caption display** by driving a standard OBS **Text (GDI+) source** that the
  plugin creates (or the user selects), so styling comes from OBS and no
  external file is polled.
- Transcription links `parakeet.dll` in-process: no `parakeet-server`, no HTTP,
  no `ctypes`, no second process.
- Two transcription modes: cache-aware streaming (word-by-word, commits at
  `<EOU>`) and segmented (pause-based, for non-streaming models).
- Filter properties cover model path, library path, language, mode, and caption
  limits; settings persist in the scene collection.
- The existing `parakeet-caption-bridge` repository is **not** modified. It stays
  as the non-OBS/CLI tool and as the reference implementation whose behaviour
  and measurements this plugin must match.

## Capabilities

### New Capabilities

- `caption-capture`: tapping the audio of any OBS source without changing it,
  per-instance lifecycle, and delivering speech to the transcriber off the audio
  thread.
- `caption-transcription`: loading parakeet.cpp models in-process, choosing
  streaming or segmented decoding, and degrading safely when the model, library,
  or GPU is unavailable.
- `caption-display`: driving a standard OBS text source with the rolling caption
  set, including creation, selection, rolling limits and cleanup.

### Modified Capabilities

(none — this is a new repository with no existing specs)

## Impact

- New repository: `C:\src\obs-parakeet-captions` (git, OpenSpec).
- New build chain: CMake + MSVC + libobs/obs-deps for OBS 33.x, producing a
  plugin DLL loaded from `obs-plugins\64bit`.
- New dependencies: libobs headers/import library, obs-deps runtime, and
  `parakeet.dll` + a GGUF model supplied by the user (not redistributed).
- Behaviour parity target: the streaming path validated in
  `parakeet-caption-bridge` (11.55 s clip, 41 ms warm; two-utterance clip with
  words after `<EOU>`; captions committed by timestamp boundary, not event).
- Operational impact: OBS upgrades now require rebuilding the plugin against the
  matching libobs; the Python project is unaffected.
