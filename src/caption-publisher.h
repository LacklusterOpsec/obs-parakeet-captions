#pragma once

/* Coalesced, UI-thread caption text publisher.
 *
 * The transcription worker only writes the latest complete caption text into
 * this object; at most one UI task is queued at a time and it applies the
 * newest state (plus any updates that arrived while it was applying). This
 * keeps OBS text-source resolution/update calls off the worker's audio-feed
 * path. The publisher is refcounted so a queued UI task can outlive the worker
 * stopping without touching freed memory. */
typedef struct pc_publisher pc_publisher;

pc_publisher *pc_publisher_create(const char *text_name);
void pc_publisher_destroy(pc_publisher *p);

/* Thread-safe. Copy `text` into the latest slot; queues one coalesced UI task. */
void pc_publisher_publish(pc_publisher *p, const char *text);
