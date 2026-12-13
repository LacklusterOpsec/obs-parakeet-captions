# Design

## Context

- `add-speaker-identity` introduces a per-filter bank of `{label, centroid,
  samples, last_score}` persisted as `speakers.json`, tagged with the encoder
  family and weights hash.
- OBS properties are rebuilt from `get_properties`; dynamic content comes from
  the plugin's own state, and buttons get the filter through
  `obs_properties_add_button2`.
- Caption lines are pushed to the text source and to the SRT as they commit;
  there is no back-reference from a cue to a speaker entry.

## Goals / Non-Goals

**Goals**: names that stick, a one-click fix for a split voice, no rewriting of
what was already said, and a UI that survives OBS's properties lifecycle.

**Non-Goals**: voice enrollment from files, registry import/export, colours,
and automatic name suggestion from context.

## Decisions

### Names live on the bank entry, not on the model index

A rename rewrites the entry's `label` in the bank and saves it. Every later
match uses that name. No separate mapping table, so there is one source of truth
and no chance of a stale alias.

### Merge is a weighted centroid

Merging A into B keeps B's name, combines the centroids weighted by sample
count, sums the counts (capped), and keeps the higher last score. A is removed.
This is the same arithmetic as enrolling another clip, so a merged speaker
behaves exactly like one enrolled from both.

### History is not rewritten

Renaming changes future lines. Lines already published to the text source and
cues already in the SRT keep their text: the SRT is a record of what was said
and shown, and rewriting it after the fact would make the file disagree with the
recording. The README states this.

### UI: one list, two actions, one text field

- A comma-free list property shows `Name (12 samples, 0.91)` per entry.
- **Rename to:** a text property plus a button; the selected entry is renamed.
- **Merge selected into…**: a second list of the other entries plus a button.
- Both buttons return `true` so OBS rebuilds the pane with the new labels.

The pane is a *view* of the bank at open time; nothing here runs on the audio
thread or blocks a caption.

### Merge cannot exceed the speaker cap

The cap stays 16. Merging reduces the count; renaming never changes it. If the
bank is full, merging is the documented way to make room.

## Risks / Trade-offs

- **A rename while a worker holds the bank** → the worker reads names under the
  same lock the UI writes them; the caption path takes a copy of the string.
- **A user merges two genuinely different people** → labels collapse; raising
  the threshold first would have been better. The sample count and score shown
  next to each entry are the evidence for that decision.
- **Properties rebuilt on every click** → the list is bounded (16 entries), so
  the cost is trivial.

## Migration Plan

Additive: with no bank (identity off), the section is hidden. Names default to
`Speaker N` and persist with the bank.

## Open Questions

Deferred: enrolling from a WAV, exporting the registry for another machine, and
whether a renamed speaker should be preferred when a new voice scores close to
two entries.
