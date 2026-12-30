#pragma once

#include "parakeet-attrib.h"

/* Picks the speaker whose time-stamped segment overlaps [start, end) most.
 * Searches both ended (`segs_a`) and currently open (`segs_b`) segments.
 * Returns the speaker index, or -1 when nothing overlaps. Pure and host-testable. */
int pc_attrib_pick_speaker(const pc_diar_segment *segs_a, int count_a,
			   const pc_diar_segment *segs_b, int count_b, double start, double end);
