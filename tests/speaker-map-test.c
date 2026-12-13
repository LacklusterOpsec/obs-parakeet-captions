/*
 * speaker-map-test.c - label stability and turn grouping.
 */

#include <stdio.h>
#include <string.h>

#include "speaker-map.h"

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
	pc_speaker_map m;

	memset(&m, 0, sizeof(m));

	check("first speaker is 1", pc_speaker_map_label(&m, 0) == 1);
	check("second speaker is 2", pc_speaker_map_label(&m, 1) == 2);

	/* Stable when a speaker returns after another has talked. */
	check("speaker 0 again", pc_speaker_map_label(&m, 0) == 1);
	check("unchanged count", m.count == 2);

	/* A new index after a gap gets the next number. */
	check("third speaker is 3", pc_speaker_map_label(&m, 2) == 3);
	check("count is 3", m.count == 3);

	/* Invalid indices do not allocate. */
	check("negative index", pc_speaker_map_label(&m, -1) == 0);
	check("out of range index", pc_speaker_map_label(&m, 99) == 0);
	check("count unchanged by invalid", m.count == 3);

	/* The map is bounded; filling it does not overflow. */
	{
		pc_speaker_map full;
		int i;
		int last = 0;

		memset(&full, 0, sizeof(full));
		for (i = 0; i < 16; ++i)
			last = pc_speaker_map_label(&full, i);
		check("sixteenth index labels", last == 16);
		check("map reports full", full.count == 16);
	}

	/* Turn grouping: same label within 1.5 s continues the line. */
	check("same label, 0.5 s gap", pc_turn_continues("Speaker 1", "Speaker 1", 0.5));
	check("same label, 1.49 s gap", pc_turn_continues("Speaker 1", "Speaker 1", 1.49));
	check("same label, 1.5 s gap breaks",
	      !pc_turn_continues("Speaker 1", "Speaker 1", 1.5));
	check("different label breaks", !pc_turn_continues("Speaker 1", "Speaker 2", 0.2));
	check("no previous label", !pc_turn_continues("", "Speaker 1", 0.2));
	check("no current label", !pc_turn_continues("Speaker 1", "", 0.2));
	check("negative gap breaks", !pc_turn_continues("Speaker 1", "Speaker 1", -1.0));

	printf("%s\n", failures ? "speaker-map: FAILED" : "speaker-map: all checks passed");
	return failures ? 1 : 0;
}
