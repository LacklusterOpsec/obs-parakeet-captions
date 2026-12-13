# Tasks

## 1. Grouping and lookup

- [x] 1.1 Add a recursive `find_prop` that also searches group contents, and
  switch every callback to it
- [x] 1.2 Group the properties into Model, Captioning, Speaker Diarization,
  Subtitles, Model Manager and Status, and verify each renders as a frame

## 2. Conditional diarization

- [x] 2.1 Add a modified callback on Speaker labels that enables/disables the
  diarization model, speaker encoder, threshold and latency
- [x] 2.2 Apply the initial state at build time, verified with labels off
  (disabled) and on (enabled) without reopening the dialog

## 3. Labels, ranges and hints

- [x] 3.1 Put ranges in the caption-lines, line-length, threshold and SRT-offset
  labels
- [x] 3.2 Mark the optional paths (parakeet.dll, VAD, diarization, speaker
  encoder, SRT) as optional in their labels
- [x] 3.3 Add a long description to the bundle component explaining what it
  selects

## 4. Status

- [x] 4.1 Replace the attached-source and worker lines with a single capture
  indicator plus the worker status
- [x] 4.2 Remove the ABI number from user-facing status strings and confirm it
  is logged at model load
- [x] 4.3 Show download progress while a transfer runs, and verify with a live
  download

## 5. Actions

- [x] 5.1 Disable Cancel while no transfer runs, Use until the selection is on
  disk, and Download when the selection is not a catalogue entry
- [x] 5.2 Verify each button's state follows a download through start, cancel
  and completion

## 6. Verification

- [x] 6.1 Verify the whole pane in OBS: groups, conditional fields, ranges,
  hints, status and button states
- [x] 6.2 Update the README with a pane overview and note the vertical-button
  limitation

## Workflow follow-up

- Run `openspec validate --strict` before archiving.
