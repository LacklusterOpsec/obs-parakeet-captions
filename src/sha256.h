#pragma once

#include <stddef.h>
#include <stdint.h>

/* Minimal SHA-256, enough to verify a downloaded model against the digest
 * published in the Hugging Face metadata. */

typedef struct {
	uint32_t state[8];
	uint64_t bits;
	unsigned char buffer[64];
	size_t used;
} pc_sha256;

void pc_sha256_init(pc_sha256 *ctx);
void pc_sha256_update(pc_sha256 *ctx, const void *data, size_t len);
/* Writes 64 lowercase hex characters plus a terminator into `hex`. */
void pc_sha256_final(pc_sha256 *ctx, char *hex, size_t hex_len);

/* Convenience: digest a whole file. Returns 0 on success. */
int pc_sha256_file(const char *path, char *hex, size_t hex_len);
