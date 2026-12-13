# Proposal

## Why

The filter's properties pane grew feature by feature: one flat list of twenty
rows, no grouping, diarization fields that look required even with labels off,
sliders with no stated range, optional fields indistinguishable from required
ones, and a status block that reads like a debug dump ("streaming (abi 11)").

That pane is where a user confirms the plugin is working. It currently makes
that harder than it should, and it exposes an internal ABI number.

## What Changes

- Group the properties into titled frames: **Model**, **Captioning**,
  **Speaker Diarization**, **Subtitles**, **Model Manager**, **Status**.
- Disable the four diarization fields unless **Speaker labels** is on, and say
  in the label that they are optional.
- State ranges in the slider labels (lines 1–5, line length 2–30 s, threshold
  0.30–0.95, SRT offset ±30 s).
- Mark optional paths as optional in their labels (bundled runtime, VAD,
  diarization, speaker encoder, SRT).
- Status group: a single "Capturing from <source>" / "Not capturing" line,
  download progress while a transfer runs, and **no ABI number**; the ABI is
  logged once at load instead.
- Model Manager: **Cancel download** enabled only while a transfer runs, **Use
  selected model** only when the selection is on disk, **Download** only when
  the selection is a catalogue entry.
- Tooltip on the bundle component explaining what it selects.

## Out of scope

Horizontal button layout: native `obs_properties` always stacks buttons
vertically. Recorded as a known limitation in the README rather than faked with
a custom Qt widget.
