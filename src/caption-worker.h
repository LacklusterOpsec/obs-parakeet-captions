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
	const char *device;      /* "", "cpu", or runtime device name (CUDA0/Vulkan1) */
	int allow_device_reset;  /* nonzero only when no other worker uses the runtime */
	/* Optional: called on the worker thread once the model/device is loaded
	 * (or load fails) so an open properties pane can re-query its rows. */
	void (*notify)(void *user);
	void *notify_user;
	/* Optional auto-reset Windows event (HANDLE as void*) signalled by the
	 * audio callback when new frames enter the ring; worker waits on it. */
	void *wake_event;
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
/* Active runtime compute device after model load (e.g. "Vulkan0"), or "". */
const char *pc_worker_device(const pc_worker *worker);
/* Number of live workers across all Parakeet filters in this OBS process. */
int pc_worker_active_count(void);

/* Mode the worker settled into: streaming (EOU), speaker-attributed streaming,
 * or segmented with optional VAD and labels. Never NULL. */
const char *pc_worker_mode(const pc_worker *worker);

/* Speaker bank access for the properties pane. Safe to call from the UI while
 * the worker is matching; the worker takes the same lock. */
int pc_worker_speaker_count(pc_worker *worker);
int pc_worker_speaker_info(pc_worker *worker, int index, char *name, size_t name_len,
			   int *samples, float *score);
int pc_worker_speaker_rename(pc_worker *worker, int index, const char *name);
int pc_worker_speaker_merge(pc_worker *worker, int source, int target);
