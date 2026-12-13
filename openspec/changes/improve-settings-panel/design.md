# Design

## Context

- The pane is built with native `obs_properties_t`; there is no Qt widget of our
  own. Buttons always stack vertically.
- Button and modified callbacks receive the **topmost** properties object
  (`get_topmost_parent`), while a group owns its children in a separate
  `obs_properties_t`. `obs_properties_get()` only walks direct children, so any
  property placed in a group becomes unreachable by name from a callback.
- Model-manager callbacks already look properties up by name
  (`obs_properties_get(props, "model_download")`), and the speaker callbacks do
  the same.

## Goals / Non-Goals

**Goals**: a pane that reads top-down, fields that only appear relevant when
relevant, and a status area that answers "is it working?" at a glance.

**Non-Goals**: custom Qt drawing, button rows, per-property colours, live
refresh while the dialog is open (OBS rebuilds on apply).

## Decisions

### A recursive property lookup is required

Add `find_prop(props, name)` that walks direct children and recurses into
`obs_property_group_content()`. Every callback uses it instead of
`obs_properties_get()`, so grouping cannot silently break the refresh of a list
or an enable state.

### Groups, with the callbacks attached to the group that owns the field

`obs_properties_add_group()` with `OBS_GROUP_NORMAL`. Each group is built in its
own `obs_properties_t` and filled before being attached, so the fill helpers can
keep taking a properties object.

### Visibility uses enable, not hide

Diarization fields are **disabled** rather than hidden: a disabled row still
teaches that the option exists, which hidden rows do not. The modified callback
on `labels_enabled` sets them, and the initial state is applied at build time
from the filter's current settings (OBS does not call modified callbacks for
initial display).

### Status is presentation, not the log

The worker keeps its technical detail in the OBS log. The pane shows one line
for capture state, one for the worker's own status, download progress when a
transfer is running, and the model folder. `abi N` is dropped from all status
strings; it is logged once when the model loads.

### Button enablement is derived, not remembered

At rebuild time: Cancel = a transfer is running; Use = the selected catalogue
entry is present on disk; Download = the selected entry is a catalogue entry and
not present. OBS rebuilds the pane after every button returns true, so this
needs no extra state.

### Ranges live in labels

OBS has no tooltip affordance users reliably find; a range in the label is
always visible. Long descriptions are added only for the bundle component, where
the explanation is too long for a label.

## Risks / Trade-offs

- **Groups break naive lookups** → mitigated by `find_prop` and by verifying
  each button against the live pane.
- **Disabled rows can look broken** → the labels say "(optional)" so a disabled
  field reads as "not needed now", not "unavailable".
- **ABI removal** → support questions lose an easy data point; it is in the log,
  and the status still reports the runtime path.

## Migration Plan

Presentation only: no settings keys change, so existing scenes load unchanged.
