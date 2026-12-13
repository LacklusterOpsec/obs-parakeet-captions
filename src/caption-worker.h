#pragma once

#include "audio-ring.h"

typedef struct pc_worker pc_worker;

/* Everything a worker needs, filled by the filter from its settings. Strings
 * are copied, so they may point at temporary buffers. */
typedef struct {
	const char *library_path;
	const char *model_path;
	const char *language;
	const char *text_name;
	const char *srt_path;
	const char *component;
	const char *vad_path;   /* explicit VAD model, or NULL/"" to use the bundle */
	const char *diar_path;  /* explicit diarization model, or NULL/"" */
	const char *speaker_path; /* explicit speaker encoder, or NULL/"" for the bundle */
	int lines;
	int max_segment_seconds;
	double srt_offset_s;
	int labels_enabled;
	int diar_latency; /* 0 model, 1 low, 2 very low, 3 ultra low */
	float speaker_threshold;
} pc_worker_config;

/* Starts the transcription worker: drains the ring, resamples to 16 kHz,
 * segments on pauses and transcribes with parakeet.dll. Loading happens on the
 * worker thread so activation never blocks OBS. Returns NULL only if the thread
 * cannot be created. */
pc_worker *pc_worker_start(pc_ring *ring, int source_rate, const pc_worker_config *config);

void pc_worker_stop(pc_worker *worker);

/* Human-readable state for the properties pane (may be a load error). */
const char *pc_worker_status(const pc_worker *worker);
