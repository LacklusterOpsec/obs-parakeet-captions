#include "audio-ring.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

struct pc_ring {
	float *buffer;
	size_t capacity; /* power of two */
	atomic_uint_fast64_t write_index;
	atomic_uint_fast64_t read_index;
	atomic_uint_fast64_t dropped;
};

static size_t next_power_of_two(size_t n)
{
	size_t p = 4096;
	while (p < n)
		p <<= 1;
	return p;
}

pc_ring *pc_ring_create(size_t capacity_frames)
{
	pc_ring *ring = calloc(1, sizeof(*ring));
	if (!ring)
		return NULL;

	ring->capacity = next_power_of_two(capacity_frames);
	ring->buffer = calloc(ring->capacity, sizeof(float));
	if (!ring->buffer) {
		free(ring);
		return NULL;
	}

	atomic_init(&ring->write_index, 0);
	atomic_init(&ring->read_index, 0);
	return ring;
}

void pc_ring_destroy(pc_ring *ring)
{
	if (!ring)
		return;
	free(ring->buffer);
	free(ring);
}

size_t pc_ring_write(pc_ring *ring, const float *frames, size_t count)
{
	uint64_t write, read;
	size_t free_frames, first;

	if (!ring || !frames || count == 0)
		return 0;

	write = atomic_load_explicit(&ring->write_index, memory_order_relaxed);
	read = atomic_load_explicit(&ring->read_index, memory_order_acquire);

	free_frames = ring->capacity - (size_t)(write - read);
	if (count > free_frames) {
		atomic_fetch_add_explicit(&ring->dropped, count - free_frames,
					  memory_order_relaxed);
		count = free_frames;
	}
	if (count == 0)
		return 0;

	first = ring->capacity - (size_t)(write & (ring->capacity - 1));
	if (first > count)
		first = count;

	memcpy(ring->buffer + (write & (ring->capacity - 1)), frames, first * sizeof(float));
	if (count > first) {
		memcpy(ring->buffer, frames + first, (count - first) * sizeof(float));
	}

	atomic_store_explicit(&ring->write_index, write + count, memory_order_release);
	return count;
}

size_t pc_ring_read(pc_ring *ring, float *out, size_t max_frames)
{
	uint64_t write, read;
	size_t available, first;

	if (!ring || !out || max_frames == 0)
		return 0;

	read = atomic_load_explicit(&ring->read_index, memory_order_relaxed);
	write = atomic_load_explicit(&ring->write_index, memory_order_acquire);

	available = (size_t)(write - read);
	if (available > max_frames)
		available = max_frames;
	if (available == 0)
		return 0;

	first = ring->capacity - (size_t)(read & (ring->capacity - 1));
	if (first > available)
		first = available;

	memcpy(out, ring->buffer + (read & (ring->capacity - 1)), first * sizeof(float));
	if (available > first)
		memcpy(out + first, ring->buffer, (available - first) * sizeof(float));

	atomic_store_explicit(&ring->read_index, read + available, memory_order_release);
	return available;
}

void pc_ring_discard(pc_ring *ring)
{
	uint64_t write;

	if (!ring)
		return;
	write = atomic_load_explicit(&ring->write_index, memory_order_acquire);
	atomic_store_explicit(&ring->read_index, write, memory_order_release);
	atomic_store_explicit(&ring->dropped, 0, memory_order_relaxed);
}

void pc_ring_keep_latest(pc_ring *ring, size_t keep_frames)
{
	uint64_t write, read, new_read;

	if (!ring)
		return;
	write = atomic_load_explicit(&ring->write_index, memory_order_acquire);
	read = atomic_load_explicit(&ring->read_index, memory_order_relaxed);
	if (write <= read)
		return;
	if ((uint64_t)(write - read) <= (uint64_t)keep_frames)
		return;
	new_read = write - (uint64_t)keep_frames;
	if (new_read > read)
		atomic_store_explicit(&ring->read_index, new_read, memory_order_release);
}

size_t pc_ring_available(const pc_ring *ring)
{
	uint64_t write, read;

	if (!ring)
		return 0;

	write = atomic_load_explicit(&ring->write_index, memory_order_acquire);
	read = atomic_load_explicit(&ring->read_index, memory_order_acquire);
	return (size_t)(write - read);
}

uint64_t pc_ring_dropped(const pc_ring *ring)
{
	return ring ? atomic_load_explicit(&ring->dropped, memory_order_relaxed) : 0;
}
