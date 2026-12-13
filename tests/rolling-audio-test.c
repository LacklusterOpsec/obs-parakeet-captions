/*
 * rolling-audio-test.c - window retention and late-event slicing.
 */

#include <stdio.h>
#include <string.h>

#include "rolling-audio.h"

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
	pc_roll r;
	float block[1000];
	float out[4000];
	size_t got;
	int i;

	for (i = 0; i < 1000; ++i)
		block[i] = (float)i;

	check("init", pc_roll_init(&r, 3000) == 0);
	check("base is zero", pc_roll_base(&r) == 0);

	/* Three blocks of 1000: the window is exactly full. */
	pc_roll_append(&r, block, 1000);
	pc_roll_append(&r, block, 1000);
	pc_roll_append(&r, block, 1000);
	check("total after three blocks", r.total == 3000);
	check("base stays zero", pc_roll_base(&r) == 0);

	/* A fourth block evicts the first. */
	pc_roll_append(&r, block, 1000);
	check("total after four blocks", r.total == 4000);
	check("base advanced by one block", pc_roll_base(&r) == 1000);
	check("length capped", r.length == 3000);

	/* Late slice inside the window: absolute 1500..2000 -> block values. */
	got = pc_roll_slice(&r, 1500, 2000, out, 4000);
	check("late slice length", got == 500);
	check("late slice content", out[0] == 500.0f && out[499] == 999.0f);

	/* Slice that predates the window is clipped to the retained part. */
	got = pc_roll_slice(&r, 0, 1200, out, 4000);
	check("clipped slice length", got == 200);
	check("clipped slice content", out[0] == 0.0f && out[199] == 199.0f);

	/* Everything older than the window yields nothing. */
	check("fully evicted slice", pc_roll_slice(&r, 0, 900, out, 4000) == 0);

	/* End beyond what has been appended is clipped, not read past the end. */
	got = pc_roll_slice(&r, 3900, 9999, out, 4000);
	check("future slice clipped", got == 100 && out[99] == 999.0f);

	/* Output capacity is respected. */
	check("out capacity respected", pc_roll_slice(&r, 1000, 3000, out, 100) == 100);

	/* A block larger than the window keeps only its tail. */
	{
		static float big[5000];
		for (i = 0; i < 5000; ++i)
			big[i] = (float)(10000 + i);
		pc_roll_append(&r, big, 5000);
		check("oversized block total", r.total == 9000);
		got = pc_roll_slice(&r, 6000, 9000, out, 4000);
		check("oversized block keeps the tail", got == 3000 && out[0] == 12000.0f);
	}

	pc_roll_free(&r);
	check("free clears", r.data == NULL && r.total == 0);

	printf("%s\n", failures ? "rolling-audio: FAILED" : "rolling-audio: all checks passed");
	return failures ? 1 : 0;
}
