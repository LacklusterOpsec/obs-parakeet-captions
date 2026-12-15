# Tasks

## 1. Worker mode

- [x] 1.1 Add `pc_worker_mode()` returning the mode string built at worker
  setup (streaming EOU, speaker-attributed streaming, segmented + VAD + labels)
- [x] 1.2 Change the initial worker status to "waiting for speech" so it does
  not duplicate the Mode row

## 2. Status rows

- [x] 2.1 Present Capture, Mode, Status and Download as labelled rows
- [x] 2.2 Set info types explicitly: normal for idle/running/done/cancelled,
  error for a failed download; verify idle is default colour and a failure is
  red (unit-test the classification)
- [x] 2.3 Move the model-folder path into the Model group

## 3. Hints

- [x] 3.1 State the blank behaviour for VAD, diarization, speaker encoder and
  SRT labels

## 4. State matrix verification

- [x] 4.1 Stage a downloaded selection and verify Download disabled, Use
  enabled
- [x] 4.2 Stage an absent selection and verify Download enabled, Cancel and Use
  disabled
- [x] 4.3 Start a transfer (103 MB model), verify Cancel enabled / Download
  disabled and the Download row shows progress, then cancel and verify the
  cancelled row and partial file kept
- [x] 4.4 Verify Browse buttons are disabled with their fields when labels are
  off

## 5. Verification

- [x] 5.1 Verify the whole pane in OBS and update the README status description

## Workflow follow-up

- Run `openspec validate --strict` before archiving.
