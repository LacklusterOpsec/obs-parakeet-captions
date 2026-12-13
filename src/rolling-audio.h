#pragma once

#include <stddef.h>
#include <stdint.h>

/* A fixed-capacity ring of mono float samples with absolute indexing.
 *
 * The VAD reports events late — a `start` can describe audio that arrived in an
 * earlier block — so segments are sliced from this window by absolute sample
 * index instead of from "now". */
typedef struct {
	float *data;
	size_t capacity; /* samples held at most */
	size_t length;   /* samples currently held */
	uint64_t total;  /* samples ever appended (the time base) */
} pc_roll;

int pc_roll_init(pc_roll *r, size_t capacity);
void pc_roll_free(pc_roll *r);

/* Drops earlier samples when full. */
void pc_roll_append(pc_roll *r, const float *pcm, size_t frames);

/* Absolute index of the oldest retained sample (== total - length). */
uint64_t pc_roll_base(const pc_roll *r);

/* Copies the absolute range [start, end). Samples outside the retained window
 * are clipped. Returns the number of samples written. */
size_t pc_roll_slice(const pc_roll *r, uint64_t start, uint64_t end, float *out,
		     size_t out_capacity);
