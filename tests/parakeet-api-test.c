/*
 * Host-free tests for the parakeet.dll loader's error mapping.
 * No model, no GPU: only the failure paths that must never crash OBS.
 */

#include <stdio.h>
#include <string.h>

#include "parakeet-api.h"

static int failures;

#define CHECK(cond, what)                                                                          \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			printf("FAIL %s:%d: %s (err=%s)\n", __FILE__, __LINE__, what, err);        \
			failures++;                                                                \
		}                                                                                  \
	} while (0)

int main(void)
{
	char err[256] = {0};
	char out[128];
	pc_parakeet *pk;

	/* Empty paths are a configuration error, not a crash. */
	pk = pc_pk_open("", "", NULL, err, sizeof(err));
	CHECK(pk == NULL, "empty paths should fail");
	CHECK(strstr(err, "required") != NULL, "empty paths should explain");
	pc_pk_close(pk);

	/* A path that does not exist reports the path, not an exception. */
	err[0] = 0;
	pk = pc_pk_open("C:/definitely/missing/parakeet.dll", "C:/missing/model.gguf", NULL, err,
			sizeof(err));
	CHECK(pk == NULL, "missing dll should fail");
	CHECK(strstr(err, "could not load") != NULL, "missing dll should explain");
	pc_pk_close(pk);

	/* Transcribing without a model must be rejected. */
	err[0] = 0;
	CHECK(pc_pk_transcribe(NULL, NULL, 0, 16000, "en", out, sizeof(out), err, sizeof(err)) == -1,
	      "null transcribe should fail");
	CHECK(strstr(err, "no model") != NULL, "null transcribe should explain");

	/* Streaming on a null handle must be rejected. */
	CHECK(pc_pk_stream_open(NULL, "en") == NULL, "null stream should fail");
	CHECK(pc_pk_stream_feed(NULL, NULL, 0, out, sizeof(out), err, sizeof(err)) == -1,
	      "null feed should fail");
	pc_pk_stream_close(NULL);

	if (failures) {
		printf("%d check(s) failed\n", failures);
		return 1;
	}
	printf("parakeet api: all error-mapping checks passed\n");
	return 0;
}
