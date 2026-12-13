/*
 * Catalogue check: fetch the published model list from Hugging Face.
 * Needs network access; prints the first entries and fails if none parse.
 */

#include <stdio.h>
#include <string.h>

#include "model-catalog.h"

int main(void)
{
	pc_model_entry entries[128];
	char err[256] = {0};
	int count, i;

	count = pc_catalog_fetch(entries, 128, err, sizeof(err));
	if (count < 0) {
		printf("FAIL: %s\n", err);
		return 1;
	}

	printf("catalogue: %d model file(s)\n", count);
	for (i = 0; i < count && i < 6; ++i) {
		printf("  %-46s %7.1f MB  %s\n", entries[i].path, entries[i].size / 1048576.0,
		       entries[i].sha256[0] ? "sha256" : "no-lfs");
	}

	/* A digest is what makes a download verifiable; at least most entries
	 * should carry one. */
	{
		int with_digest = 0;
		for (i = 0; i < count; ++i)
			if (entries[i].sha256[0])
				with_digest++;
		printf("with sha256: %d/%d\n", with_digest, count);
		if (with_digest == 0) {
			printf("FAIL: no entry carried a digest\n");
			return 1;
		}
	}

	printf("catalog: all checks passed\n");
	return 0;
}
