/*
 * speaker-embed-test.c - prove the speaker encoder binding end to end.
 *
 *   speaker-embed-test <library> <model> <a.f32> <b.f32>
 *
 * The files are raw mono float32 at 16 kHz. Embeds A twice (determinism) and B
 * (a different voice), prints the encoder fingerprint and dimensions, and
 * fails if the two embeddings of A differ or A and B are indistinguishable.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "parakeet-api.h"

static float *read_raw(const char *path, size_t *frames)
{
	FILE *fp = fopen(path, "rb");
	long size;
	float *data;

	if (!fp) {
		printf("FAIL cannot open %s\n", path);
		return NULL;
	}
	fseek(fp, 0, SEEK_END);
	size = ftell(fp);
	fseek(fp, 0, SEEK_SET);
	if (size <= 0) {
		fclose(fp);
		return NULL;
	}

	data = malloc((size_t)size);
	if (!data) {
		fclose(fp);
		return NULL;
	}
	if (fread(data, 1, (size_t)size, fp) != (size_t)size) {
		free(data);
		fclose(fp);
		return NULL;
	}
	fclose(fp);
	*frames = (size_t)size / sizeof(float);
	return data;
}

static double cosine(const float *a, const float *b, int dim)
{
	double dot = 0.0, na = 0.0, nb = 0.0;
	int i;

	for (i = 0; i < dim; ++i) {
		dot += (double)a[i] * b[i];
		na += (double)a[i] * a[i];
		nb += (double)b[i] * b[i];
	}
	if (na <= 0.0 || nb <= 0.0)
		return 0.0;
	return dot / (sqrt(na) * sqrt(nb));
}

int main(int argc, char **argv)
{
	pc_pk_speaker *spk;
	char err[256] = {0};
	float *a, *b, *ea, *eb, *ea2;
	size_t fa = 0, fb = 0;
	int dim = 0, dim2 = 0, failures = 0;
	double same, diff;

	if (argc < 5) {
		printf("usage: %s <library> <model> <a.f32> <b.f32>\n", argv[0]);
		return 2;
	}

	spk = pc_pk_speaker_open(argv[1], argv[2], NULL, err, sizeof(err));
	if (!spk) {
		printf("FAIL open: %s\n", err);
		return 1;
	}

	printf("family:   %s\n", pc_pk_speaker_family(spk));
	printf("identity: %s\n", pc_pk_speaker_identity(spk));

	a = read_raw(argv[3], &fa);
	b = read_raw(argv[4], &fb);
	if (!a || !b) {
		printf("FAIL could not read the clips\n");
		pc_pk_speaker_close(spk);
		return 1;
	}

	ea = calloc(1024, sizeof(float));
	eb = calloc(1024, sizeof(float));
	ea2 = calloc(1024, sizeof(float));

	dim = pc_pk_speaker_embed(spk, a, fa, ea, 1024, err, sizeof(err));
	if (dim <= 0) {
		printf("FAIL embed A: %s\n", err);
		failures++;
	}
	dim2 = pc_pk_speaker_embed(spk, a, fa, ea2, 1024, err, sizeof(err));
	if (dim2 != dim) {
		printf("FAIL embedding dimension changed: %d then %d\n", dim, dim2);
		failures++;
	}
	if (pc_pk_speaker_embed(spk, b, fb, eb, 1024, err, sizeof(err)) != dim) {
		printf("FAIL embed B: %s\n", err);
		failures++;
	}

	printf("dimension: %d\n", dim);
	if (dim > 0) {
		same = cosine(ea, ea2, dim);
		diff = cosine(ea, eb, dim);
		printf("cos(A,A) = %.4f  cos(A,B) = %.4f\n", same, diff);

		if (same < 0.999) {
			printf("FAIL the same clip produced different embeddings\n");
			failures++;
		}
		if (diff > 0.99) {
			printf("FAIL different voices are indistinguishable\n");
			failures++;
		}
	}

	if (!pc_pk_speaker_family(spk)[0]) {
		printf("FAIL no encoder family reported\n");
		failures++;
	}
	if (!pc_pk_speaker_identity(spk)[0]) {
		printf("FAIL no encoder identity reported\n");
		failures++;
	}

	free(a);
	free(b);
	free(ea);
	free(eb);
	free(ea2);
	pc_pk_speaker_close(spk);

	printf("%s\n", failures ? "speaker-embed: FAILED" : "speaker-embed: all checks passed");
	return failures ? 1 : 0;
}
