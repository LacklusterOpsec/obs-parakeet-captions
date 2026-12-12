/*
 * caption-worker.c - ring -> resample -> segment -> transcribe -> text source.
 *
 * One worker per filter. It owns the parakeet context (loading is slow and must
 * not run on the audio thread or during activate), resamples with libobs's own
 * resampler, and cuts segments on pauses with an energy gate. Streaming with the
 * cache-aware EOU model replaces the gate in group 5.
 */

#include "caption-worker.h"

#include <windows.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <media-io/audio-io.h>
#include <media-io/audio-resampler.h>
#include <obs-module.h>

#include "caption-text.h"
#include "parakeet-api.h"
#include "parakeet-common.h"

#define TARGET_RATE 16000
#define READ_CHUNK 4096
#define SEGMENT_MAX (TARGET_RATE * 30)
#define MIN_SPEECH_SAMPLES (TARGET_RATE / 5)   /* 200 ms */
#define END_SILENCE_SAMPLES (TARGET_RATE * 2 / 5) /* 400 ms */
#define PRE_ROLL_SAMPLES (TARGET_RATE / 10)    /* 100 ms */
#define LINE_COUNT 5
#define LINE_LEN 512

struct pc_worker {
	pc_ring *ring;
	int source_rate;
	char library[512];
	char model[512];
	char language[64];
	char text_name[160];
	char status[256];

	HANDLE thread;
	volatile LONG stop;

	pc_parakeet *pk;
	audio_resampler_t *resampler;
	float *in_buf;
	float *segment;
	size_t seg_len;
	size_t seg_cap;
	int in_speech;
	int line_capacity;
	int segment_max;
	size_t silence;
	uint64_t transcribed;
	uint64_t frames_in;  /* source-rate frames taken from the ring */
	uint64_t frames_out; /* 16 kHz frames produced */
	uint64_t loops;
	float last_rms;

	char lines[LINE_COUNT][LINE_LEN];
	int line_count;
};

static void set_status(pc_worker *w, const char *fmt, ...)
{
	va_list args;
	va_start(args, fmt);
	vsnprintf(w->status, sizeof(w->status), fmt, args);
	va_end(args);
}

static void push_line(pc_worker *w, const char *text)
{
	if (!text || !*text)
		return;

	if (w->line_count >= w->line_capacity) {
		memmove(w->lines[0], w->lines[1], (size_t)(w->line_capacity - 1) * LINE_LEN);
		w->line_count--;
	}
	snprintf(w->lines[w->line_count], LINE_LEN, "%s", text);
	w->line_count++;
}

static void publish(pc_worker *w)
{
	char text[LINE_COUNT * LINE_LEN + 8];
	obs_source_t *source;
	size_t used = 0;
	int i;

	text[0] = '\0';
	for (i = 0; i < w->line_count; ++i) {
		int n = snprintf(text + used, sizeof(text) - used, "%s%s", i ? "\n" : "", w->lines[i]);
		if (n < 0 || (size_t)n >= sizeof(text) - used)
			break;
		used += (size_t)n;
	}

	source = obs_get_source_by_name(w->text_name);
	if (source) {
		pc_text_set(source, text);
		obs_source_release(source);
	}
}

static void transcribe_segment(pc_worker *w)
{
	char text[1024];
	char err[256];

	if (w->seg_len < MIN_SPEECH_SAMPLES)
		return;

	if (!w->pk) {
		set_status(w, "no model loaded");
		return;
	}

	text[0] = '\0';
	if (pc_pk_transcribe(w->pk, w->segment, w->seg_len, TARGET_RATE, w->language, text,
			     sizeof(text), err, sizeof(err)) == 0) {
		if (*text) {
			w->transcribed++;
			push_line(w, text);
			publish(w);
			PC_LOG_INFO("worker: transcribed %.2fs -> %s", (double)w->seg_len / TARGET_RATE, text);
		}
		set_status(w, "listening (abi %d, %llu lines)", pc_pk_abi(w->pk),
			   (unsigned long long)w->transcribed);
	} else {
		set_status(w, "%s", err);
		PC_LOG_INFO("worker: %s", err);
	}
}

static void keep_preroll(pc_worker *w)
{
	if (w->seg_len > PRE_ROLL_SAMPLES) {
		memmove(w->segment, w->segment + (w->seg_len - PRE_ROLL_SAMPLES),
			PRE_ROLL_SAMPLES * sizeof(float));
		w->seg_len = PRE_ROLL_SAMPLES;
	}
}

static void append(pc_worker *w, const float *data, size_t n)
{
	if (w->seg_len + n > w->seg_cap)
		n = w->seg_cap - w->seg_len;
	if (!n)
		return;
	memcpy(w->segment + w->seg_len, data, n * sizeof(float));
	w->seg_len += n;
}

static void feed(pc_worker *w, const float *data, size_t n)
{
	size_t block = TARGET_RATE / 50; /* 20 ms */
	size_t off = 0;
	size_t i;

	while (off < n) {
		size_t take = n - off < block ? n - off : block;
		double sum = 0.0;
		for (i = 0; i < take; ++i)
			sum += (double)data[off + i] * (double)data[off + i];
		double rms = sqrt(sum / (double)(take ? take : 1));
		w->last_rms = (float)rms;

		if (rms >= 0.008) {
			if (!w->in_speech) {
				w->in_speech = 1;
				w->silence = 0;
			}
			append(w, data + off, take);
		} else if (w->in_speech) {
			append(w, data + off, take);
			w->silence += take;
			if (w->silence >= END_SILENCE_SAMPLES) {
				transcribe_segment(w);
				w->in_speech = 0;
				w->silence = 0;
				w->seg_len = 0;
			}
		} else {
			keep_preroll(w);
		}

		if (w->seg_len >= (size_t)w->segment_max) {
			transcribe_segment(w);
			w->seg_len = 0;
			w->in_speech = 0;
			w->silence = 0;
		}
		off += take;
	}
}

static DWORD WINAPI worker_main(LPVOID param)
{
	pc_worker *w = param;
	struct resample_info src = {0}, dst = {0};
	size_t max_out;

	w->pk = pc_pk_open(w->library, w->model, NULL, w->status, sizeof(w->status));
	if (!w->pk) {
		PC_LOG_INFO("worker: %s", w->status);
		return 0;
	}

	set_status(w, "model loaded (abi %d)", pc_pk_abi(w->pk));
	PC_LOG_INFO("worker: model loaded (abi %d, %s)", pc_pk_abi(w->pk), w->model);

	src.samples_per_sec = (uint32_t)w->source_rate;
	src.format = AUDIO_FORMAT_FLOAT;
	src.speakers = SPEAKERS_MONO;
	dst.samples_per_sec = TARGET_RATE;
	dst.format = AUDIO_FORMAT_FLOAT;
	dst.speakers = SPEAKERS_MONO;
	w->resampler = audio_resampler_create(&dst, &src);
	if (!w->resampler) {
		set_status(w, "could not create the 16 kHz resampler");
		return 0;
	}

	max_out = (READ_CHUNK * TARGET_RATE) / (w->source_rate > 0 ? w->source_rate : 48000) + 64;
	w->in_buf = malloc(READ_CHUNK * sizeof(float));
	w->seg_cap = SEGMENT_MAX;
	w->segment = malloc(SEGMENT_MAX * sizeof(float));
	if (!w->in_buf || !w->segment) {
		set_status(w, "out of memory");
		return 0;
	}
	(void)max_out;

	while (!InterlockedCompareExchange(&w->stop, 0, 0)) {
		uint32_t got;
		uint32_t out_frames = READ_CHUNK; /* capacity hint; set to actual below */
		uint64_t ts = 0;
		uint8_t *planes[MAX_AV_PLANES] = {0};
		const uint8_t *in_ptr = (const uint8_t *)w->in_buf;

		got = (uint32_t)pc_ring_read(w->ring, w->in_buf, READ_CHUNK);
		if (!got) {
			Sleep(10);
			continue;
		}

		/* The resampler allocates and owns the output; it writes its plane
		 * pointers into `planes`. They stay valid until the next call. */
		if (!audio_resampler_resample(w->resampler, planes, &out_frames, &ts, &in_ptr, got))
			continue;

		w->frames_in += got;
		w->frames_out += out_frames;
		w->loops++;
		if (w->loops == 1) {
			const float *first = (const float *)planes[0];
			PC_LOG_INFO("worker: first block in[0..3]=%.4f %.4f %.4f %.4f out[0..3]=%.4f %.4f %.4f %.4f",
				    w->in_buf[0], w->in_buf[1], w->in_buf[2], w->in_buf[3],
				    first[0], first[1], first[2], first[3]);
		}
		if ((w->loops % 500) == 0) {
			/* Cheap liveness signal: silence vs no-audio-at-all is the first
			 * question when captions do not appear. */
			PC_LOG_INFO("worker: in=%llus out=%llus rms=%.4f speech=%d seg=%.2fs lines=%llu",
				    (unsigned long long)(w->frames_in / (uint64_t)w->source_rate),
				    (unsigned long long)(w->frames_out / TARGET_RATE), w->last_rms,
				    w->in_speech, (double)w->seg_len / TARGET_RATE,
				    (unsigned long long)w->transcribed);
		}

		feed(w, (const float *)planes[0], out_frames);
	}

	if (w->seg_len >= MIN_SPEECH_SAMPLES)
		transcribe_segment(w);

	return 0;
}

pc_worker *pc_worker_start(pc_ring *ring, int source_rate, const char *library_path,
			   const char *model_path, const char *language, const char *text_name,
			   int lines, int max_segment_seconds)
{
	pc_worker *w = calloc(1, sizeof(*w));

	if (!w)
		return NULL;

	if (lines < 1)
		lines = 1;
	if (lines > LINE_COUNT)
		lines = LINE_COUNT;
	if (max_segment_seconds < 2)
		max_segment_seconds = 2;
	if (max_segment_seconds > 30)
		max_segment_seconds = 30;
	w->line_capacity = lines;
	w->segment_max = max_segment_seconds * TARGET_RATE;

	w->ring = ring;
	w->source_rate = source_rate > 0 ? source_rate : 48000;
	snprintf(w->library, sizeof(w->library), "%s", library_path ? library_path : "");
	snprintf(w->model, sizeof(w->model), "%s", model_path ? model_path : "");
	snprintf(w->language, sizeof(w->language), "%s", language ? language : "");
	snprintf(w->text_name, sizeof(w->text_name), "%s", text_name ? text_name : "");
	set_status(w, "starting");

	w->thread = CreateThread(NULL, 0, worker_main, w, 0, NULL);
	if (!w->thread) {
		free(w);
		return NULL;
	}
	return w;
}

void pc_worker_stop(pc_worker *w)
{
	if (!w)
		return;

	InterlockedExchange(&w->stop, 1);
	if (w->thread) {
		WaitForSingleObject(w->thread, 5000);
		CloseHandle(w->thread);
	}

	pc_pk_close(w->pk);
	if (w->resampler)
		audio_resampler_destroy(w->resampler);
	free(w->in_buf);
	free(w->segment);
	free(w);
}

const char *pc_worker_status(const pc_worker *w)
{
	return w ? w->status : "";
}
