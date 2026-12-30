/*
 * Host-free tests for the audio tap: ring ordering/overflow and downmix.
 * No OBS, no GPU, no model: `cmake --build --preset windows-x64 --target check-audio`.
 */

#include <stdio.h>
#include <stdlib.h>

#include "audio-ring.h"
#include "audio-tap.h"

static int failures;

#define CHECK(cond, ...)                                                                           \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			printf("FAIL %s:%d: ", __FILE__, __LINE__);                                \
			printf(__VA_ARGS__);                                                       \
			printf("\n");                                                              \
			failures++;                                                                \
		}                                                                                  \
	} while (0)

static void test_ring_ordering(void)
{
	const size_t block = 1000;
	pc_ring *ring = pc_ring_create(4096);
	float *write_buf = malloc(block * sizeof(float));
	float *read_buf = malloc(block * sizeof(float));
	long long produced = 0, consumed = 0;
	int pass;

	CHECK(ring != NULL, "ring create failed");

	for (pass = 0; pass < 5; ++pass) {
		size_t i;
		for (i = 0; i < block; ++i)
			write_buf[i] = (float)((produced + (long long)i) % 977);
		CHECK(pc_ring_write(ring, write_buf, block) == block, "write %d rejected", pass);
		produced += (long long)block;

		if (pass >= 1) {
			size_t got = pc_ring_read(ring, read_buf, block);
			CHECK(got == block, "read %d returned %zu", pass, got);
			for (i = 0; i < got; ++i) {
				float expect = (float)((consumed + (long long)i) % 977);
				if (read_buf[i] != expect) {
					CHECK(0, "frame %zu = %f, want %f", i, read_buf[i], expect);
					break;
				}
			}
			consumed += (long long)got;
		}
	}

	/* Wrap: the tail above fills past the end of the buffer. */
	CHECK(pc_ring_available(ring) == (size_t)(produced - consumed), "available mismatch");
	free(read_buf);
	free(write_buf);
	pc_ring_destroy(ring);
}

static void test_ring_overflow_drops_incoming(void)
{
	pc_ring *ring = pc_ring_create(4096);
	float *big = calloc(5000, sizeof(float));
	size_t accepted;

	accepted = pc_ring_write(ring, big, 5000);
	CHECK(accepted == 4096, "accepted %zu, want 4096", accepted);
	CHECK(pc_ring_dropped(ring) == 904, "dropped %llu, want 904",
	      (unsigned long long)pc_ring_dropped(ring));
	CHECK(pc_ring_write(ring, big, 10) == 0, "full ring accepted data");

	free(big);
	pc_ring_destroy(ring);
}

static void test_ring_discard(void)
{
	pc_ring *ring = pc_ring_create(4096);
	float in[16] = {0};
	float *big = calloc(5000, sizeof(float));
	float out[16];
	size_t accepted;

	CHECK(ring != NULL && big != NULL, "discard setup allocation failed");
	CHECK(pc_ring_write(ring, in, 10) == 10, "discard setup write failed");
	accepted = pc_ring_write(ring, big, 5000);
	CHECK(pc_ring_available(ring) == 4096, "ring not full before discard (%zu)",
	      pc_ring_available(ring));
	CHECK(pc_ring_dropped(ring) > 0, "expected overflow before discard");
	(void)accepted;

	pc_ring_discard(ring);
	CHECK(pc_ring_available(ring) == 0, "discard left %zu frames queued",
	      pc_ring_available(ring));
	CHECK(pc_ring_dropped(ring) == 0, "discard did not reset dropped counter");
	CHECK(pc_ring_read(ring, out, 16) == 0, "discard left readable data");

	CHECK(pc_ring_write(ring, in, 8) == 8, "write after discard failed");
	CHECK(pc_ring_read(ring, out, 16) == 8, "read after discard returned wrong count");
	free(big);
	pc_ring_destroy(ring);
}

static void test_ring_keep_latest(void)
{
	pc_ring *ring = pc_ring_create(4096);
	float in[3000];
	float out[3000];
	size_t got, i;

	CHECK(ring != NULL, "keep-latest ring create failed");
	for (i = 0; i < 3000; ++i)
		in[i] = (float)i;
	CHECK(pc_ring_write(ring, in, 3000) == 3000, "keep-latest write failed");
	pc_ring_keep_latest(ring, 100);
	CHECK(pc_ring_available(ring) == 100, "keep-latest left %zu frames",
	      pc_ring_available(ring));
	got = pc_ring_read(ring, out, 3000);
	CHECK(got == 100, "keep-latest read returned %zu", got);
	for (i = 0; i < got; ++i)
		CHECK(out[i] == in[2900 + i], "keep-latest frame %zu = %f", i, out[i]);

	/* Keeping more than available is a no-op; zero clears the queue. */
	CHECK(pc_ring_write(ring, in, 50) == 50, "keep-latest second write failed");
	pc_ring_keep_latest(ring, 500);
	CHECK(pc_ring_available(ring) == 50, "keep-latest enlarged queue");
	pc_ring_keep_latest(ring, 0);
	CHECK(pc_ring_available(ring) == 0, "keep-latest zero left data");
	pc_ring_destroy(ring);
}

static void test_downmix(void)
{
	float a[4] = {1.0f, 2.0f, 3.0f, 4.0f};
	float b[4] = {3.0f, 4.0f, 5.0f, 6.0f};
	float out[4];
	float *two[2] = {a, b};
	float *one[1] = {a};
	float *with_null[2] = {a, NULL};
	float *eight[8] = {a, NULL, b, NULL, NULL, NULL, NULL, NULL};
	int i;

	pc_downmix(out, one, 1, 4);
	for (i = 0; i < 4; ++i)
		CHECK(out[i] == a[i], "mono copy [%d] = %f", i, out[i]);

	pc_downmix(out, two, 2, 4);
	for (i = 0; i < 4; ++i)
		CHECK(out[i] == (a[i] + b[i]) / 2.0f, "stereo [%d] = %f", i, out[i]);

	/* A NULL plane must be skipped, not dereferenced (the old VST crash). */
	pc_downmix(out, with_null, 2, 4);
	for (i = 0; i < 4; ++i)
		CHECK(out[i] == a[i], "null-plane [%d] = %f", i, out[i]);

	pc_downmix(out, eight, 8, 4);
	for (i = 0; i < 4; ++i)
		CHECK(out[i] == (a[i] + b[i]) / 2.0f, "eight-plane [%d] = %f", i, out[i]);

	pc_downmix(out, eight, 8, 0);
	CHECK(1, "zero frames");
}

int main(void)
{
	test_ring_ordering();
	test_ring_overflow_drops_incoming();
	test_ring_discard();
	test_ring_keep_latest();
	test_downmix();

	if (failures) {
		printf("%d check(s) failed\n", failures);
		return 1;
	}
	printf("audio tap: all checks passed\n");
	return 0;
}
