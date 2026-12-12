#pragma once

#include "audio-ring.h"

typedef struct pc_worker pc_worker;

/* Starts the transcription worker: drains the ring, resamples to 16 kHz,
 * segments on pauses and transcribes with parakeet.dll. Loading happens on the
 * worker thread so activation never blocks OBS. Returns NULL only if the thread
 * cannot be created. */
pc_worker *pc_worker_start(pc_ring *ring, int source_rate, const char *library_path,
			   const char *model_path, const char *language, const char *text_name,
			   int lines, int max_segment_seconds, const char *srt_path,
			   double srt_offset_s, const char *component);

void pc_worker_stop(pc_worker *worker);

/* Human-readable state for the properties pane (may be a load error). */
const char *pc_worker_status(const pc_worker *worker);
