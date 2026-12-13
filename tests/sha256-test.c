/*
 * sha256-test.c - known-answer tests for the digest used by the downloader.
 */

#include <stdio.h>
#include <string.h>

#include "sha256.h"

static int check(const char *label, const char *data, size_t len, const char *want)
{
	pc_sha256 ctx;
	char hex[65];

	pc_sha256_init(&ctx);
	pc_sha256_update(&ctx, data, len);
	pc_sha256_final(&ctx, hex, sizeof(hex));

	if (strcmp(hex, want) != 0) {
		printf("FAIL %s\n  want %s\n  got  %s\n", label, want, hex);
		return 1;
	}
	printf("ok   %s\n", label);
	return 0;
}

int main(void)
{
	int failures = 0;
	char big[1000];
	size_t i;

	failures += check("empty", "", 0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
	failures += check("abc", "abc", 3,
			  "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
	failures += check("448-bit",
			  "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
			  strlen("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
			  "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

	/* Streamed in awkward pieces: the buffer logic must not change the digest. */
	{
		pc_sha256 ctx, one;
		char hex[65], hex2[65];
		const char *alphabet = "abcdefghijklmnopqrstuvwxyz0123456789";
		size_t len = strlen(alphabet);

		pc_sha256_init(&ctx);
		for (i = 0; i < len; i += 7)
			pc_sha256_update(&ctx, alphabet + i, (len - i) < 7 ? (len - i) : 7);
		pc_sha256_final(&ctx, hex, sizeof(hex));

		pc_sha256_init(&one);
		pc_sha256_update(&one, alphabet, len);
		pc_sha256_final(&one, hex2, sizeof(hex2));

		if (strcmp(hex, hex2) != 0) {
			printf("FAIL streamed digest differs\n");
			failures++;
		} else {
			printf("ok   streamed\n");
		}
	}

	memset(big, 'a', sizeof(big));
	failures += check("1000 x a", big, sizeof(big),
			  "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3");

	printf("%s\n", failures ? "sha256: FAILED" : "sha256: all checks passed");
	return failures ? 1 : 0;
}
