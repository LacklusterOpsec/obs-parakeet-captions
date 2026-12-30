#include "attrib-map.h"

int pc_attrib_pick_speaker(const pc_diar_segment *segs_a, int count_a,
			   const pc_diar_segment *segs_b, int count_b, double start, double end)
{
	int best = -1;
	double best_overlap = 0.0;

	for (int pass = 0; pass < 2; ++pass) {
		const pc_diar_segment *segs = pass == 0 ? segs_a : segs_b;
		int count = pass == 0 ? count_a : count_b;

		for (int i = 0; segs && i < count; ++i) {
			double lo = start > segs[i].start ? start : segs[i].start;
			double hi = end < segs[i].end ? end : segs[i].end;
			double overlap = hi - lo;

			if (overlap > best_overlap) {
				best_overlap = overlap;
				best = segs[i].speaker;
			}
		}
	}
	return best;
}
