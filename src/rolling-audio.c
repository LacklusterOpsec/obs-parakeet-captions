/*
 * rolling-audio.c - the last N seconds of mono audio, addressable by absolute
 * sample index. See rolling-audio.h for why VAD needs this.
 */

#include "rolling-audio.h"

#include <stdlib.h>
#include <string.h>

int pc_roll_init(pc_roll *r, size_t capacity)
{
	if (!r || capacity == 0)
		return -1;

	r->data = malloc(capacity * sizeof(float));
	if (!r->data)
		return -1;
	r->capacity = capacity;
	r->length = 0;
	r->total = 0;
	return 0;
}

void pc_roll_free(pc_roll *r)
{
	if (!r)
		return;
	free(r->data);
	r->data = NULL;
	r->capacity = 0;
	r->length = 0;
	r->total = 0;
}

void pc_roll_append(pc_roll *r, const float *pcm, size_t frames)
{
	if (!r || !r->data || !pcm || frames == 0)
		return;

	if (frames >= r->capacity) {
		memcpy(r->data, pcm + (frames - r->capacity), r->capacity * sizeof(float));
		r->length = r->capacity;
		r->total += frames;
		return;
	}

	if (r->length + frames > r->capacity) {
		size_t drop = r->length + frames - r->capacity;

		memmove(r->data, r->data + drop, (r->length - drop) * sizeof(float));
		r->length -= drop;
	}

	memcpy(r->data + r->length, pcm, frames * sizeof(float));
	r->length += frames;
	r->total += frames;
}

uint64_t pc_roll_base(const pc_roll *r)
{
	return r ? r->total - r->length : 0;
}

size_t pc_roll_slice(const pc_roll *r, uint64_t start, uint64_t end, float *out,
		     size_t out_capacity)
{
	uint64_t base;
	size_t offset, count;

	if (!r || !out || out_capacity == 0 || end <= start)
		return 0;

	base = pc_roll_base(r);
	if (start < base)
		start = base;
	if (end > r->total)
		end = r->total;
	if (end <= start)
		return 0;

	offset = (size_t)(start - base);
	count = (size_t)(end - start);
	if (count > out_capacity)
		count = out_capacity;

	memcpy(out, r->data + offset, count * sizeof(float));
	return count;
}
