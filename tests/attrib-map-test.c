/*
 * attrib-map-test.c - segment-to-utterance speaker attribution, model-free.
 */

#include <stdio.h>

#include "attrib-map.h"

static int failures;

static void check(const char *label, int ok)
{
	if (ok) {
		printf("ok   %s\n", label);
	} else {
		printf("FAIL %s\n", label);
		failures++;
	}
}

int main(void)
{
	pc_diar_segment ended[] = {{0, 0.0, 1.0}, {1, 1.2, 2.5}, {0, 3.0, 4.0}};
	pc_diar_segment active[] = {{1, 5.0, 6.0}};

	check("single overlap", pc_attrib_pick_speaker(ended, 3, active, 1, 1.4, 2.0) == 1);
	check("best overlap wins",
	      pc_attrib_pick_speaker(ended, 3, active, 1, 0.8, 1.7) == 1);
	check("active segment resolves", pc_attrib_pick_speaker(ended, 3, active, 1, 5.2, 5.8) == 1);
	check("no overlap is unresolved", pc_attrib_pick_speaker(ended, 3, active, 1, 2.6, 2.9) == -1);
	check("empty lists unresolved", pc_attrib_pick_speaker(NULL, 0, NULL, 0, 0.0, 1.0) == -1);

	printf("%s\n", failures ? "attrib-map: FAILED" : "attrib-map: all checks passed");
	return failures ? 1 : 0;
}
