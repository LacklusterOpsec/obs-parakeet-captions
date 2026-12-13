# Tasks

## 1. Bank operations

- [x] 1.1 Add `rename(index, name)` and `merge(source, target)` to the identity
  bank, with the weighted centroid and capped count, verified with synthetic
  vectors
- [ ] 1.2 Add a query that returns label, sample count and last score per entry,
  verified against a known bank
- [x] 1.3 Persist renames and merges through the existing `speakers.json` save,
  verified across a reload

## 2. Properties UI

- [x] 2.1 Show the enrolled speakers as a list with name, sample count and last
  score, and verify it reflects the loaded bank
- [x] 2.2 Add a name field and a Rename button that rename the selected entry
  and rebuild the pane, verified while captions run
- [x] 2.3 Add a second list and a Merge button that merge the selected entry
  into the chosen one, verified by the entry count dropping by one

## 3. Correctness and safety

- [x] 3.1 Verify renaming does not alter caption text already published or SRT
  cues already written
- [x] 3.2 Verify the UI and the worker do not race: rename while matching is in
  progress, with the caption continuing
- [x] 3.3 Verify merging at the speaker cap frees a slot for a new voice

## 4. Verification and docs

- [x] 4.1 Run a three-voice session, rename one speaker and merge two others,
  and verify later lines and the next session use the corrected names
- [x] 4.2 Update the README with the speaker list, rename/merge semantics, and
  the rule that history is not rewritten

## Workflow follow-up

- Implement after `add-speaker-identity` lands; the bank is its dependency.
- Run `openspec validate --strict` before archiving.
