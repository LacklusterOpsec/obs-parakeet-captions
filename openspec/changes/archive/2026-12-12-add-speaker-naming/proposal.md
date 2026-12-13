# Proposal

## Why

`add-speaker-identity` makes labels follow the voice instead of the model's
index, but it stops at `Speaker 1..N`. On real material that is still not what a
viewer reads: the host, the guest, and the caller have names. And identity
decisions are not always right — the same voice may be enrolled twice, or two
similar voices merged — so a user needs a way to correct the bank rather than
accept wrong labels for a whole session.

The encoder registry already supports named entries; this change exposes that
through the filter properties.

## What Changes

- A **speaker list** in the filter properties: every enrolled voice with its
  label, sample count and last similarity score.
- **Rename**: give a speaker a name; new caption lines use it.
- **Merge**: collapse two labels into one, combining their centroids — the fix
  when one person was enrolled twice.
- Names and merges **persist** in the same `speakers.json`, tagged with the
  encoder as before; a changed encoder still starts empty.
- Renaming does **not** rewrite history: caption lines and SRT cues already
  written keep the text they had, because the SRT is a record.

Not in scope: enrolling a voice from a file (the CLI's `enroll`), importing a
registry from another machine, and per-speaker colours.

## Impact

- Depends on `add-speaker-identity` (the bank and the persisted registry).
- Extends the `speaker-labels` capability with naming and merging requirements.
- Bank module gains query/rename/merge operations; the properties pane gains a
  dynamic speaker section.
