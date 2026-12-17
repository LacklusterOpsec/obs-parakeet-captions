# Design

## Context

See `proposal.md` for motivation. Current state that constrains the approach:

- OBS 33.0.3 x64 is installed at `C:\Program Files\obs-studio`; it ships no
  headers or import libraries, so libobs must be obtained and built.
- `parakeet.dll` (ABI 11) and models live in a local `C:\Models\parakeet` folder;
  the source tree is `C:\src\parakeet.cpp` at `01abde8`.
- The Python project already established behaviour worth preserving: 41 ms warm
  transcription of an 11.55 s clip, streaming with words after `<EOU>`, and the
  rule that a caption line is committed by timestamp boundary, not by the event.
- Toolchain present: MSVC 2022 Build Tools, CMake 3.31.6, Ninja, git.
- Lesson from the VST tap: an audio callback that indexes past `numInputs`
  faults OBS; the plugin must be defensive in the audio path.

## Goals / Non-Goals

**Goals**

- One DLL that OBS loads as a normal plugin, exposing a filter and a display
  source.
- Transcription and captioning entirely in-process, no IPC and no text file.
- Behavioural parity with the Python streaming path, verified on the same clips.
- A build that can be reproduced locally and re-pointed at a new OBS version.

**Non-Goals**

- Linux/macOS builds (structure stays portable, only Windows is verified).
- Bundling models; the user supplies GGUF paths.
- Replacing the Python project, which remains the CLI/non-OBS tool.
- Diarization, sound-event captions, or speaker naming.

## Decisions

### Native plugin over VST/Python bridge

A libobs plugin owns the audio filter, the model session, and the rendering, so
there is no socket, no extra process, and no file polling. Alternatives: keep
the VST tap (no SDK, but no real UI and an audio detour) or extend the bridge
with a plugin that shells out (still two processes). Rejected because the point
of this change is removing those seams.

### Build with obs-plugintemplate, pinned to OBS 33.x

The template brings `buildspec.json`, CMake presets, and the obs-deps bundle
that libobs needs; hand-rolling the libobs build is more work and more fragile.
Trade-off: a first build downloads dependencies and takes a while; the pin
means an OBS major upgrade requires a rebuild (accepted, it is inherent).

### Two plugin objects: filter + a driven text source

A filter cannot draw into the canvas, and reimplementing styled text (fonts,
outline, shadow, background, alignment, DPI) is a large amount of work for no
gain. OBS already has a mature text source. The plugin therefore registers only
the audio filter, and the filter creates (or selects) a standard
`text_gdiplus_v3` source and writes caption text into it. This is the approach
obs-localvocal uses (`LocalVocal Subtitles`, `text_gdiplus_v3`, added to the
current scene via `obs_frontend_get_current_scene`). Alternative: a custom-draw
display source — rejected as a renderer reimplementation with worse styling.

### Link `parakeet.dll` directly

`parakeet-server` is documented upstream as an example, serves one request at a
time, and adds a WAV round trip. The C API is stable at ABI 11 and already
exercised from this machine. Alternative: run the server and POST segments —
rejected for latency, process count, and model-switching limits.

### Streaming first, segmented fallback

The cache-aware EOU model gives word-by-word output; that is the differentiator
versus a segmented pipeline. The same code path must still work with a
non-streaming model, so the worker chooses per model capability at load time.

The segmented fallback cuts on an energy gate (20 ms RMS, 400 ms of silence to
end a segment, 12 s maximum). parakeet.cpp's Silero VAD was considered for this
and is not used: the primary path (EOU streaming) needs no VAD at all, and the
gate is dependency-free and good enough to prove the non-streaming path. Revisit
if the fallback becomes the default for low-end machines.

### Threading model

Audio callback: downmix the non-NULL planes into one channel, append to a
single-producer/single-consumer ring, return immediately. No allocation, no
locks, no model calls, no OBS state. Worker thread: owns the parakeet context,
drains the ring, resamples to 16 kHz with libobs's `audio_resampler`, feeds the
stream, commits lines. Graphics/UI thread: the filter writes the text source
only from `activate`/`update`/`deactivate`, never from the audio callback.

When the worker falls behind, the ring refuses incoming frames (`pc_ring_write`
returns short) rather than evicting unread audio: each index then has exactly one
writer, so the ring needs no compare-exchange loop and the audio thread cannot
race the consumer. The cost is a bounded gap in the transcript, which is
preferable to unbounded latency or a lock in the audio path.

### Commit by timestamp boundary

The streaming decoder finalizes an utterance's last word up to ~1.5 s after the
`<EOU>` that closes it. Committing on the event visibly splits a sentence, so
the worker records the boundary and commits when a word past it appears, or at
shutdown. This encodes the behaviour measured in the Python project.

### Caption state and identity

Each filter instance has a stable id (filter UUID from `obs_data`), a display
name, and the source name it is attached to. The registry exposes a read-only
snapshot; the display source selects by id and falls back to "most recent
active" when unset.

## Risks / Trade-offs

- **libobs ABI coupling** → pin the OBS version in `buildspec.json`, document
  the rebuild step, and keep the plugin's libobs usage to public API
  (`obs_source_info`, properties helpers, text rendering).
- **First build is heavy** (obs-studio + obs-deps download) → do it once, cache
  the build directory, and keep the deps version pinned.
- **Crashing inside OBS** → never trust host array sizes (index only
  `numInputs`/`numOutputs`), no blocking calls in the audio callback, validate
  every parakeet return, and keep a guard-page harness test in the repo.
- **GPU contention with the encoder** → default to the 110M model in docs,
  expose model choice, and report VRAM/load failures instead of retrying
  silently.
- **DLL name collision with obs-localvocal** → both plugins need a `ggml.dll`.
  Windows resolves imports by base name, so whichever build OBS loads first wins
  and the other fails with `error 127`. The plugin detects this, names the
  conflict in its properties pane, and the workaround is to disable/remove
  obs-localvocal. A static/vendored parakeet build is the real fix; see Open
  Questions.
- **Model licensing** → do not bundle weights; NVIDIA's EOU model is under the
  NVIDIA Open Model License, so the user downloads it.
- **Audio/video drift in captions** → timestamps come from the model's stream
  clock; expose an offset for recordings started later.

## Migration Plan

1. New repo (`obs-parakeet-captions`); the Python project is untouched.
2. Port the two behaviours that cost real debugging time: streaming commit by
   boundary, and the guarded-planes harness.
3. Parity check: same two-utterance clip and the same 11.55 s clip must produce
   equivalent text and comparable latency.
4. Rollback: users can keep using `parakeet-caption-bridge` with the VST filter;
   nothing in this change modifies it.

## Open Questions

- **Coexistence with obs-localvocal.** Both need `ggml.dll`; Windows reuses the
  already-loaded module by name, so they cannot run together while parakeet is
  loaded dynamically. Deferred: decide whether v1 documents "remove localvocal"
  or a follow-up change vendors parakeet.cpp into the plugin (no shared DLLs, at
  the cost of a much larger binary).
- Deferred to later changes: whether a single `Audio Monitor` style alias source
  is useful, and whether caption history should be exportable as SRT.
