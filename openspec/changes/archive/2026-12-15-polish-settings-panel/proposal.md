# Proposal

## Why

Round 1 grouped the pane; round 2 looks at what the grouped pane actually says.

- The worker state ("streaming") sits as an unlabelled orphan between the
  capture indicator and the download line.
- "No download running." was seen in warning colour, which reads as a problem
  when it is the normal idle state.
- The status lines have no shared shape (one has a bullet, one doesn't, one is
  coloured), so they do not scan as a table.
- The static model-folder path sits at the bottom of a block of live state.
- Optional-path hints are inconsistent: parakeet.dll explains its fallback, the
  VAD and SRT fields only say "(optional)".
- The model-manager button states were only checked for one selection.

## What Changes

- Status becomes four labelled rows: **Capture**, **Mode**, **Status**,
  **Download**.
- Every info line states its type explicitly: normal for idle/running/done/
  cancelled, error only for a failed transfer or a worker error.
- The model-folder path moves into the **Model** group beside the model path.
- Optional paths all say what happens when blank.
- A state-matrix check of the model-manager buttons: absent, present,
  downloading, cancelled, done — staging the selection through the scene file
  where the combo popup cannot be driven by UIA.
- Browse buttons are verified disabled alongside their fields (already true;
  recorded so it stays true).

## Out of scope

Live ticking progress (native `obs_properties` has no timer; Refresh list
rebuilds the pane) and horizontal button rows.
