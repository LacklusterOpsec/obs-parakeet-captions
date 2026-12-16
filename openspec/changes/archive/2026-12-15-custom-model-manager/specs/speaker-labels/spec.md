# Spec Delta

## Purpose

Rename and merge move from the cramped native properties into the speaker
manager window, without changing what they mean.

## MODIFIED Requirements

### Requirement: Enrolled speakers can be renamed

When speaker identity is active, the speaker manager opened from the filter
properties SHALL list the enrolled speakers and allow renaming one, and
subsequent caption lines MUST use the new name.

#### Scenario: Rename during a session
- **WHEN** the user renames a speaker while captions are running
- **THEN** later lines from that voice are prefixed with the new name

#### Scenario: Rename persists
- **WHEN** the filter is restarted with the same encoder
- **THEN** the renamed speaker is still listed under the new name

### Requirement: Duplicate speakers can be merged

The speaker manager SHALL allow merging one speaker into another, and the result
MUST behave as a single speaker from then on.

#### Scenario: One person enrolled twice
- **WHEN** two entries turn out to be the same voice and the user merges them
- **THEN** one entry remains, its centroid combines both, and later lines use
  the surviving name

#### Scenario: Merging frees a slot
- **WHEN** the bank is at its speaker cap and two entries are merged
- **THEN** a new voice can be enrolled again
