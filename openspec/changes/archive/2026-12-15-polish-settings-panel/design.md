# Design

## Context

- OBS 33 has `OBS_TEXT_INFO_NORMAL` (default, plain text),
  `OBS_TEXT_INFO_WARNING` (orange, `text-warning`) and `OBS_TEXT_INFO_ERROR`
  (red, `text-danger`), selected with `obs_property_text_set_info_type()`.
- The worker knows its own mode (streaming EOU, speaker-attributed streaming,
  segmented with/without VAD and labels) but exposed only a free-text status.
- A QComboBox popup cannot be driven reliably through UIA, so button-state
  checks stage the selected model in the scene file before OBS starts.

## Decisions

### Four labelled rows

```
Capture:  ● Active (WinMic)      |  ○ Inactive
Mode:     streaming (EOU)        |  segmented + VAD + labels  |  —
Status:   listening (12 lines)   |  labels (2 speakers, 0.87) |  Idle
Download: Idle                   |  Running - 12.3 / 103.6 MB (12%)
                                 |  Cancelled - 60.2 MB kept
                                 |  Failed - digest mismatch
```

The prefix lives in the displayed string, not a separate label property: OBS
info rows have no label/value split, and a fixed prefix reads as a table in the
left-aligned column.

### The worker reports its mode separately from its status

`pc_worker_mode()` returns the mode string built once when the worker finishes
setting up; the existing status keeps the changing detail ("listening (12
lines)", "labels (…)", errors). The initial "streaming" status becomes
"waiting for speech" so it does not duplicate the Mode row.

### Colour carries severity, nothing else

Neutral lines use `OBS_TEXT_INFO_NORMAL`. `Warning`/`Error` are reserved for a
failed transfer or a worker error message; cancelled and idle are normal.

### Model folder is static information

It moves to the Model group as a normal info row after Bundle component, out of
the block of live state.

### Optional hints say what blank does

- VAD: bundle's VAD component if present, otherwise the energy gate.
- Diarization / speaker encoder: the bundle's `diar` / `voice` component.
- Subtitles: no SRT export.
- parakeet.dll already says "bundled runtime if blank".

## Risks / Trade-offs

- Long labels on the left column may wrap; acceptable, the text is the point.
- Staging selection through the scene file needs a restart per state (5 states,
  ~20 s each), which is why the states are checked once and not on every build.
