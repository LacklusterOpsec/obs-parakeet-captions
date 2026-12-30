/*
 * speaker-bank-test.c - matching, enrollment, rename/merge and persistence.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "speaker-bank.h"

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
	pc_speaker_bank bank;
	float v1[4] = {1.0f, 0.0f, 0.0f, 0.0f};
	float v2[4] = {0.0f, 1.0f, 0.0f, 0.0f};
	float v1b[4] = {3.0f, 0.05f, 0.0f, 0.0f};
	float score = 0.0f;
	int created = 0;
	int a, b, c;
	char err[256] = {0};
	char path[600];

	pc_bank_init(&bank);
	check("init empty", bank.count == 0 && bank.dim == 0);

	a = pc_bank_identify(&bank, v1, 4, 0.70f, &score, &created);
	check("first voice enrolled", a == 0 && created == 1 && bank.count == 1);
	check("default name", strcmp(bank.entries[0].name, "Speaker 1") == 0);

	/* Same voice, perturbed: matches, no new entry. */
	b = pc_bank_identify(&bank, v1b, 4, 0.70f, &score, &created);
	check("same voice matches", b == a && created == 0 && bank.count == 1);
	check("similarity is high", score > 0.99f);
	check("centroid kept one sample cap", bank.entries[0].samples >= 1);

	/* A different voice is enrolled as the second speaker. */
	c = pc_bank_identify(&bank, v2, 4, 0.70f, &score, &created);
	check("second voice enrolled", c == 1 && created == 1 && bank.count == 2);
	check("second name", strcmp(bank.entries[1].name, "Speaker 2") == 0);

	/* Wrong dimension is refused rather than scored. */
	check("dimension mismatch refused", pc_bank_match(&bank, v1, 3, NULL) == -1);
	check("identify with wrong dim", pc_bank_identify(&bank, v1, 3, 0.7f, NULL, NULL) == -1);

	/* Rename is a bank operation. */
	check("rename", pc_bank_rename(&bank, 0, "Anna") == 0 &&
				strcmp(bank.entries[0].name, "Anna") == 0);
	check("empty rename refused", pc_bank_rename(&bank, 0, "") == -1);

	/* Merge folds the source into the target and keeps the target's name. */
	{
		pc_speaker_bank m;
		float x[4] = {1.0f, 0.0f, 0.0f, 0.0f};
		float y[4] = {0.9f, 0.1f, 0.0f, 0.0f};

		pc_bank_init(&m);
		pc_bank_enroll(&m, x, 4, "Host");
		pc_bank_enroll(&m, y, 4, "Dup");
		check("merge reduces count", pc_bank_merge(&m, 1, 0) == 0 && m.count == 1);
		check("merge keeps target name", strcmp(m.entries[0].name, "Host") == 0);
		check("merge keeps target centroid dominant", m.entries[0].centroid[0] > 0.9f);
	}

	/* At the cap a new voice returns the best match instead of growing. */
	{
		pc_speaker_bank full;
		float vec[4];
		int i;

		pc_bank_init(&full);
		for (i = 0; i < PC_SPEAKER_MAX; ++i) {
			memset(vec, 0, sizeof(vec));
			vec[i % 4] = 1.0f + (float)i * 0.01f;
			pc_bank_enroll(&full, vec, 4, NULL);
		}
		check("bank filled", full.count == PC_SPEAKER_MAX);
		memset(vec, 0, sizeof(vec));
		vec[0] = -1.0f; /* orthogonal to every centroid */
		check("cap does not grow", pc_bank_identify(&full, vec, 4, 0.99f, NULL, NULL) >= 0 &&
						  full.count == PC_SPEAKER_MAX);
		check("merge frees a slot", pc_bank_merge(&full, 1, 0) == 0 &&
						   full.count == PC_SPEAKER_MAX - 1);
	}

	/* Persistence round trip. */
	snprintf(path, sizeof(path), "%s\\pc-bank-test.json", getenv("TEMP") ? getenv("TEMP") : ".");
	pc_bank_rename(&bank, 0, "Anna");
	snprintf(bank.family, sizeof(bank.family), "voicedetect:test:x:4");
	snprintf(bank.identity, sizeof(bank.identity), "sha256:aaaa");
	check("save", pc_bank_save(&bank, path) == 0);

	{
		pc_speaker_bank loaded;

		pc_bank_init(&loaded);
		check("load", pc_bank_load(&loaded, path, "voicedetect:test:x:4", "sha256:aaaa", err,
					   sizeof(err)) == 0);
		check("loaded count", loaded.count == 2);
		check("loaded name", strcmp(loaded.entries[0].name, "Anna") == 0);
		check("loaded dim", loaded.dim == 4);

		/* Same family, different weights: warn but keep names. */
		err[0] = '\0';
		pc_bank_init(&loaded);
		check("weights mismatch warns", pc_bank_load(&loaded, path, "voicedetect:test:x:4",
							     "sha256:bbbb", err, sizeof(err)) == 1);
		check("names kept", loaded.count == 2 && strcmp(loaded.entries[0].name, "Anna") == 0);
		check("warning mentions weights", strstr(err, "weights") != NULL);

		/* Different family: start empty. */
		err[0] = '\0';
		pc_bank_init(&loaded);
		check("family mismatch resets", pc_bank_load(&loaded, path, "voicedetect:other:y:4",
							     "sha256:cccc", err, sizeof(err)) == 1);
		check("reset is empty", loaded.count == 0);
		check("reset explains", strstr(err, "encoder") != NULL);
	}

	remove(path);
	printf("%s\n", failures ? "speaker-bank: FAILED" : "speaker-bank: all checks passed");
	return failures ? 1 : 0;
}
