# Spec Delta

## Purpose

Add default speed/quality guidance and column sorting to the Models tab so the
catalogue is easier to choose from without knowing every model family.

## ADDED Requirements

### Requirement: Models expose speed/quality guidance and sorting

The window SHALL show a **Speed / Quality** column with a 0–10 heuristic balance score (the geometric mean of speed and quality, with the breakdown in the row and header tooltips) for known captioning ASR models, show no estimate for helper or unknown files, and open sorted by that score descending. Clicking any column header SHALL sort rows ascending or descending, using numeric ordering for Size and Speed / Quality, while preserving the current selection and text filter.

#### Scenario: Default order
- **WHEN** the Models tab opens with catalogue entries
- **THEN** known ASR models are ordered by descending Speed / Quality balance and helper/unknown files show no estimate at the bottom

#### Scenario: Sort by column
- **WHEN** the user clicks Size, Name, Family, Licence, State or Speed / Quality
- **THEN** rows sort by that column, repeat clicks toggle direction, and the filter and selected model remain applied
