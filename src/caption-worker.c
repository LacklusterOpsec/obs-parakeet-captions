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
#include "srt-writer.h"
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
	char component[64];
	char language[64];
	char text_name[160];
	char status[256];
	char srt_path[512];
	double srt_offset;
	pc_srt *srt;

	HANDLE thread;
	volatile LONG stop;

	pc_parakeet *pk;
	audio_resampler_t *resampler;
	float *in_buf;
	float *segment;
	size_t seg_len;
	size_t seg_cap;
	int in_speech;
	double seg_start_s;
	int line_capacity;
	int segment_max;
	size_t silence;
	uint64_t transcribed;
	uint64_t frames_in;  /* source-rate frames taken from the ring */
	uint64_t frames_out; /* 16 kHz frames produced */
	uint64_t loops;
	ULONGLONG last_audio_ms;
	float last_rms;

	char lines[LINE_COUNT][LINE_LEN];
	int line_count;

	/* streaming (cache-aware EOU) state */
	pc_pk_stream *stream;
	int streaming;
	char partial[1024];
	char last_published[4096];
	char json[32768];
	struct {
		char w[64];
		float start;
		float end;
	} words[512];
	int word_count;
	float boundary;
	int have_boundary;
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
	char text[4096];
	obs_source_t *source;
	size_t used = 0;
	int i;

	text[0] = '\0';
	for (i = 0; i < w->line_count; ++i) {
		int n = snprintf(text + used, sizeof(text) - used, "%s%s", used ? "\n" : "", w->lines[i]);
		if (n < 0 || (size_t)n >= sizeof(text) - used)
			break;
		used += (size_t)n;
	}
	if (w->partial[0]) {
		int n = snprintf(text + used, sizeof(text) - used, "%s%s", used ? "\n" : "",
				 w->partial);
		if (n > 0 && (size_t)n < sizeof(text) - used)
			used += (size_t)n;
	}

	/* Called on every feed; only touch OBS when the rendered text changed. */
	if (strcmp(text, w->last_published) == 0)
		return;
	snprintf(w->last_published, sizeof(w->last_published), "%s", text);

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
			if (w->srt)
				pc_srt_add(w->srt, w->seg_start_s,
					   w->seg_start_s + (double)w->seg_len / TARGET_RATE, text);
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
				w->seg_start_s = (double)w->frames_out / TARGET_RATE;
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

/* ------------------------------------------------------------------------- */
/* streaming (cache-aware EOU) helpers                                       */
/* ------------------------------------------------------------------------- */
static const char *json_skip_ws(const char *p)
{
	while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
		++p;
	return p;
}

static int json_string(const char **pp, char *out, size_t out_len)
{
	const char *p = *pp;
	size_t n = 0;

	if (*p != '"')
		return -1;
	++p;
	while (*p && *p != '"') {
		char c = *p++;
		if (c == '\\' && *p) {
			char escaped = *p++;
			c = (escaped == 'n' || escaped == 't' || escaped == 'r') ? ' ' : escaped;
		}
		if (n + 1 < out_len)
			out[n++] = c;
	}
	if (*p == '"')
		++p;
	out[n] = '\0';
	*pp = p;
	return 0;
}

static void word_add(pc_worker *w, const char *text, float start, float end)
{
	size_t capacity = sizeof(w->words) / sizeof(w->words[0]);

	if (w->word_count >= (int)capacity)
		return;

	snprintf(w->words[w->word_count].w, sizeof(w->words[0].w), "%s", text);
	w->words[w->word_count].start = start;
	w->words[w->word_count].end = end;
	w->word_count++;
}

static void parse_words(pc_worker *w, const char *json)
{
	const char *p = strstr(json, "\"words\"");

	if (!p)
		return;
	p = strchr(p, '[');
	if (!p)
		return;
	++p;

	for (;;) {
		const char *start_key, *end_key;
		char text[64];
		float start = 0.0f, end = 0.0f;

		p = strstr(p, "\"w\"");
		if (!p)
			break;
		p = strchr(p, ':');
		if (!p)
			break;
		p = json_skip_ws(p + 1);
		if (json_string(&p, text, sizeof(text)) != 0)
			break;

		start_key = strstr(p, "\"start\"");
		end_key = strstr(p, "\"end\"");
		if (start_key)
			start = (float)atof(strchr(start_key, ':') + 1);
		if (end_key)
			end = (float)atof(strchr(end_key, ':') + 1);

		if (*text)
			word_add(w, text, start, end);
	}
}

static int json_has_eou(const char *json)
{
	const char *p = strstr(json, "\"eou\"");

	if (!p)
		return 0;
	p = strchr(p, ':');
	return p ? atoi(p + 1) != 0 : 0;
}

/* The acoustic end of the utterance, from "events":[{"type":"eou",...,"t":2.48}].
 * This is later than the last word's end, which is why committing on the word
 * end splits the trailing word into the next line. Returns -1 when absent. */
static float json_eou_time(const char *json)
{
	const char *p = strstr(json, "\"type\":\"eou\"");

	if (!p)
		return -1.0f;
	p = strstr(p, "\"t\"");
	if (!p)
		return -1.0f;
	p = strchr(p, ':');
	if (!p)
		return -1.0f;
	return (float)atof(p + 1);
}

static void streaming_publish(pc_worker *w)
{
	size_t used = 0;
	int i;

	w->partial[0] = '\0';
	for (i = 0; i < w->word_count; ++i) {
		int n = snprintf(w->partial + used, sizeof(w->partial) - used, "%s%s",
				 i ? " " : "", w->words[i].w);
		if (n < 0 || (size_t)n >= sizeof(w->partial) - used)
			break;
		used += (size_t)n;
	}
	publish(w);
}

/* Commit the words that belong to the utterance the <EOU> closed. The decoder
 * finalizes the last word up to ~1.5 s after the event, so commit only when a
 * word *past* the boundary appears; otherwise "…is" / "complete …" splits. */
static void streaming_commit(pc_worker *w)
{
	char line[2048];
	size_t used = 0;
	int split, i;

	if (!w->have_boundary)
		return;

	for (split = 0; split < w->word_count; ++split) {
		if (w->words[split].end > w->boundary)
			break;
	}
	/* Wait for a word *past* the boundary. At the <EOU> feed the words array is
	 * still empty and the trailing word arrives later, so committing as soon as
	 * any word is <= boundary splits "…is" / "complete …". */
	if (split <= 0 || split >= w->word_count)
		return;

	line[0] = '\0';
	for (i = 0; i < split; ++i) {
		int n = snprintf(line + used, sizeof(line) - used, "%s%s", i ? " " : "",
				 w->words[i].w);
		if (n < 0 || (size_t)n >= sizeof(line) - used)
			break;
		used += (size_t)n;
	}

	push_line(w, line);
	w->transcribed++;
	if (w->srt && split > 0)
		pc_srt_add(w->srt, w->words[0].start, w->words[split - 1].end, line);
	PC_LOG_INFO("worker: committed -> %s", line);
	memmove(&w->words[0], &w->words[split],
		(size_t)(w->word_count - split) * sizeof(w->words[0]));
	w->word_count -= split;
	w->have_boundary = 0;
	streaming_publish(w);
}

static void streaming_flush(pc_worker *w)
{
	char line[2048];
	size_t used = 0;
	int i;

	if (w->word_count <= 0)
		return;

	line[0] = '\0';
	for (i = 0; i < w->word_count; ++i) {
		int n = snprintf(line + used, sizeof(line) - used, "%s%s", i ? " " : "",
				 w->words[i].w);
		if (n < 0 || (size_t)n >= sizeof(line) - used)
			break;
		used += (size_t)n;
	}
	push_line(w, line);
	if (w->srt && w->word_count > 0)
		pc_srt_add(w->srt, w->words[0].start, w->words[w->word_count - 1].end, line);
	w->word_count = 0;
	w->have_boundary = 0;
	w->partial[0] = '\0';
	publish(w);
}

static DWORD WINAPI worker_main(LPVOID param)
{
	pc_worker *w = param;
	struct resample_info src = {0}, dst = {0};
	size_t max_out;

	w->pk = pc_pk_open(w->library, w->model, w->component[0] ? w->component : NULL, w->status,
			   sizeof(w->status));
	if (!w->pk) {
		PC_LOG_INFO("worker: %s", w->status);
		return 0;
	}

	set_status(w, "model loaded (abi %d)", pc_pk_abi(w->pk));
	PC_LOG_INFO("worker: model loaded (abi %d, %s)", pc_pk_abi(w->pk), w->model);

	w->stream = pc_pk_stream_open(w->pk, w->language);
	w->streaming = w->stream != NULL;
	if (w->streaming) {
		set_status(w, "streaming (abi %d)", pc_pk_abi(w->pk));
		PC_LOG_INFO("worker: streaming session opened (cache-aware EOU model)");
	} else {
		PC_LOG_INFO("worker: model is not cache-aware; segmented mode");
	}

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
		w->last_audio_ms = GetTickCount64();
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
			ULONGLONG idle_ms = GetTickCount64() - w->last_audio_ms;
			PC_LOG_INFO("worker: in=%llus out=%llus words=%d lines=%llu dropped=%llu idle=%llus",
				    (unsigned long long)(w->frames_in / (uint64_t)w->source_rate),
				    (unsigned long long)(w->frames_out / TARGET_RATE), w->word_count,
				    (unsigned long long)w->transcribed,
				    (unsigned long long)pc_ring_dropped(w->ring),
				    (unsigned long long)(idle_ms / 1000));
			/* A quiet source looks identical to a stuck plugin from the
			 * outside, so say which one it is. */
			if (idle_ms > 3000)
				set_status(w, "no audio from source for %llus",
					   (unsigned long long)(idle_ms / 1000));
		}

		if (w->streaming) {
			char err[256];

			if (pc_pk_stream_feed(w->stream, (const float *)planes[0], out_frames,
					      w->json, sizeof(w->json), err, sizeof(err)) == 0) {
				parse_words(w, w->json);
				if (json_has_eou(w->json)) {
					float boundary = json_eou_time(w->json);
					float word_end = 0.0f;
					int i;
					for (i = 0; i < w->word_count; ++i) {
						if (w->words[i].end > word_end)
							word_end = w->words[i].end;
					}
					if (boundary < word_end)
						boundary = word_end;
					w->boundary = boundary > 0.0f ? boundary : 1e9f;
					w->have_boundary = 1;
				}
				streaming_commit(w);

				/* Nonstop speech may never produce <EOU>; cut the line at the
				 * configured maximum so captions (and SRT cues) keep moving. */
				if (w->word_count > 0) {
					double now = (double)w->frames_out / TARGET_RATE;
					if (now - (double)w->words[0].start >=
					    (double)w->segment_max / TARGET_RATE)
						streaming_flush(w);
				}

				streaming_publish(w);
			} else {
				set_status(w, "%s", err);
			}
		} else {
			feed(w, (const float *)planes[0], out_frames);
		}
	}

	if (w->streaming) {
		char err[256];

		if (pc_pk_stream_finalize(w->stream, w->json, sizeof(w->json), err, sizeof(err)) == 0) {
			parse_words(w, w->json);
			streaming_flush(w);
		}
		pc_pk_stream_close(w->stream);
		w->stream = NULL;
	} else if (w->seg_len >= MIN_SPEECH_SAMPLES) {
		transcribe_segment(w);
	}

	return 0;
}

pc_worker *pc_worker_start(pc_ring *ring, int source_rate, const char *library_path,
			   const char *model_path, const char *language, const char *text_name,
			   int lines, int max_segment_seconds, const char *srt_path, double srt_offset_s,
			   const char *component)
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
	snprintf(w->component, sizeof(w->component), "%s", component ? component : "");
	snprintf(w->language, sizeof(w->language), "%s", language ? language : "");
	snprintf(w->text_name, sizeof(w->text_name), "%s", text_name ? text_name : "");
	snprintf(w->srt_path, sizeof(w->srt_path), "%s", srt_path ? srt_path : "");
	w->srt_offset = srt_offset_s;
	if (w->srt_path[0]) {
		w->srt = pc_srt_open(w->srt_path, w->srt_offset);
		if (w->srt)
			PC_LOG_INFO("worker: writing subtitles to %s", w->srt_path);
		else
			PC_LOG_INFO("worker: could not open %s for writing", w->srt_path);
	}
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
	pc_srt_close(w->srt);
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
