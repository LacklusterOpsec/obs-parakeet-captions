#pragma once

#include <stddef.h>
#include <stdint.h>

/*
 * Single-producer / single-consumer ring of mono float frames.
 *
 * The producer is OBS's audio callback, the consumer is the transcription
 * worker. Both indices are atomic, so neither thread takes a lock: a slow or
 * stalled worker can never block audio delivery.
 *
 * When the worker falls behind, the *incoming* frames are dropped rather than
 * unread audio. A gap in the transcript is acceptable; unbounded latency is not.
 */
typedef struct pc_ring pc_ring;

/* capacity_frames is rounded up to a power of two (minimum 4096). */
pc_ring *pc_ring_create(size_t capacity_frames);
void pc_ring_destroy(pc_ring *ring);

/* Writes up to `count` frames. Returns frames accepted (0 when full). */
size_t pc_ring_write(pc_ring *ring, const float *frames, size_t count);

/* Reads up to `max_frames`. Returns frames read. */
size_t pc_ring_read(pc_ring *ring, float *out, size_t max_frames);

/* Discards frames already queued and resets the drop counter. Call when a new
 * worker starts so a restarted model does not process stale audio. */
void pc_ring_discard(pc_ring *ring);

/* Worker-only: retains at most the newest `keep_frames` queued frames,
 * atomically advancing the read index so stale startup audio is dropped
 * without touching the audio callback. */
void pc_ring_keep_latest(pc_ring *ring, size_t keep_frames);

size_t pc_ring_available(const pc_ring *ring);
uint64_t pc_ring_dropped(const pc_ring *ring);
