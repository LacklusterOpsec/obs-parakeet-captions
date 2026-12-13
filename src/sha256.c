/*
 * sha256.c - SHA-256 (FIPS 180-4), written for the model downloader.
 *
 * Small and dependency-free on purpose: the downloader runs inside OBS on a
 * worker thread, so pulling in OpenSSL or CNG plumbing buys nothing.
 */

#include "sha256.h"

#include <stdio.h>
#include <string.h>

#define ROTR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static const uint32_t K[64] = {
	0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4,
	0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe,
	0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f,
	0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
	0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc,
	0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
	0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116,
	0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
	0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7,
	0xc67178f2,
};

static void transform(pc_sha256 *ctx, const unsigned char block[64])
{
	uint32_t w[64], a, b, c, d, e, f, g, h;
	int i;

	for (i = 0; i < 16; ++i)
		w[i] = ((uint32_t)block[i * 4] << 24) | ((uint32_t)block[i * 4 + 1] << 16) |
		       ((uint32_t)block[i * 4 + 2] << 8) | (uint32_t)block[i * 4 + 3];
	for (; i < 64; ++i) {
		uint32_t s0 = ROTR(w[i - 15], 7) ^ ROTR(w[i - 15], 18) ^ (w[i - 15] >> 3);
		uint32_t s1 = ROTR(w[i - 2], 17) ^ ROTR(w[i - 2], 19) ^ (w[i - 2] >> 10);
		w[i] = w[i - 16] + s0 + w[i - 7] + s1;
	}

	a = ctx->state[0];
	b = ctx->state[1];
	c = ctx->state[2];
	d = ctx->state[3];
	e = ctx->state[4];
	f = ctx->state[5];
	g = ctx->state[6];
	h = ctx->state[7];

	for (i = 0; i < 64; ++i) {
		uint32_t s1 = ROTR(e, 6) ^ ROTR(e, 11) ^ ROTR(e, 25);
		uint32_t ch = (e & f) ^ (~e & g);
		uint32_t t1 = h + s1 + ch + K[i] + w[i];
		uint32_t s0 = ROTR(a, 2) ^ ROTR(a, 13) ^ ROTR(a, 22);
		uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
		uint32_t t2 = s0 + maj;

		h = g;
		g = f;
		f = e;
		e = d + t1;
		d = c;
		c = b;
		b = a;
		a = t1 + t2;
	}

	ctx->state[0] += a;
	ctx->state[1] += b;
	ctx->state[2] += c;
	ctx->state[3] += d;
	ctx->state[4] += e;
	ctx->state[5] += f;
	ctx->state[6] += g;
	ctx->state[7] += h;
}

void pc_sha256_init(pc_sha256 *ctx)
{
	static const uint32_t init[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
					 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};

	memcpy(ctx->state, init, sizeof(init));
	ctx->bits = 0;
	ctx->used = 0;
}

void pc_sha256_update(pc_sha256 *ctx, const void *data, size_t len)
{
	const unsigned char *p = data;

	ctx->bits += (uint64_t)len * 8;

	if (ctx->used) {
		size_t take = 64 - ctx->used;
		if (take > len)
			take = len;
		memcpy(ctx->buffer + ctx->used, p, take);
		ctx->used += take;
		p += take;
		len -= take;
		if (ctx->used == 64) {
			transform(ctx, ctx->buffer);
			ctx->used = 0;
		}
	}

	while (len >= 64) {
		transform(ctx, p);
		p += 64;
		len -= 64;
	}

	if (len) {
		memcpy(ctx->buffer, p, len);
		ctx->used = len;
	}
}

void pc_sha256_final(pc_sha256 *ctx, char *hex, size_t hex_len)
{
	static const char digits[] = "0123456789abcdef";
	unsigned char pad[72];
	size_t pad_len;
	uint64_t bits = ctx->bits;
	int i;

	pad_len = (ctx->used < 56) ? (56 - ctx->used) : (120 - ctx->used);
	memset(pad, 0, sizeof(pad));
	pad[0] = 0x80;
	for (i = 0; i < 8; ++i)
		pad[pad_len + i] = (unsigned char)(bits >> (56 - i * 8));
	pc_sha256_update(ctx, pad, pad_len + 8);

	if (hex_len < 65)
		return;
	for (i = 0; i < 32; ++i) {
		unsigned char byte = (unsigned char)(ctx->state[i / 4] >> (24 - (i % 4) * 8));
		hex[i * 2] = digits[byte >> 4];
		hex[i * 2 + 1] = digits[byte & 0xf];
	}
	hex[64] = '\0';
}

int pc_sha256_file(const char *path, char *hex, size_t hex_len)
{
	pc_sha256 ctx;
	unsigned char buf[64 * 1024];
	FILE *fp;
	size_t got;

	fp = fopen(path, "rb");
	if (!fp)
		return -1;

	pc_sha256_init(&ctx);
	while ((got = fread(buf, 1, sizeof(buf), fp)) > 0)
		pc_sha256_update(&ctx, buf, got);
	fclose(fp);

	pc_sha256_final(&ctx, hex, hex_len);
	return 0;
}
