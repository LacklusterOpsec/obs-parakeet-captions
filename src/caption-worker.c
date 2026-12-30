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
#include "caption-publisher.h"
#include "parakeet-api.h"
#include "parakeet-attrib.h"
#include "stream-state.h"
#include "attrib-parse.h"
#include "attrib-map.h"
#include "rolling-audio.h"
#include "speaker-map.h"
#include "speaker-bank.h"
#include "model-store.h"
#include "srt-writer.h"
#include "parakeet-common.h"

#define TARGET_RATE 16000
#define READ_CHUNK 4096
#define SEGMENT_MAX (TARGET_RATE * 30)
#define VAD_WINDOW_SECONDS 30
#define DIA_CONTEXT_SECONDS 15  /* diarization needs more than one caption line */
#define MIN_EMBED_SECONDS 0.5f /* below this an embedding is not worth trusting */
#define MIN_SPEECH_SAMPLES (TARGET_RATE / 5)   /* 200 ms */
#define END_SILENCE_SAMPLES (TARGET_RATE * 2 / 5) /* 400 ms */
#define PRE_ROLL_SAMPLES (TARGET_RATE / 10)    /* 100 ms */
#define LINE_COUNT 5
#define LINE_LEN 512
#define STREAM_FEED_FRAMES 1024 /* <=64 ms at 16 kHz: at most one model chunk per JSON */
#define STREAM_WARMUP_FRAMES 1600
#define STREAM_WARMUP_STEPS 20
#define STARTUP_KEEP_SECONDS 0.5
#define ATTR_PCM_CAPACITY ((size_t)60 * TARGET_RATE)
#define ATTR_HIST_SECONDS 30
#define ATTR_SEG_MAX 256
#define ATTR_ACTIVE_MAX 32
#define ATTR_JOB_MAX 8

/* Workers currently holding a parakeet context. A device switch resets the
 * runtime's process-global backend, so it is only allowed while this is 0. */
static volatile LONG g_active_workers = 0;

struct pc_worker {
	pc_ring *ring;
	int source_rate;
	char library[512];
	char model[512];
	char component[64];
	char language[64];
	char device[48];
	char active_device[48];
	int allow_device_reset;
	void (*notify)(void *user);
	void *notify_user;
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

	/* VAD-driven segmentation */
	char vad_path[512];
	char vad_source[160];
	pc_pk_vad *vad;
	pc_roll vad_ring;   /* last 30 s of resampled audio, absolute indexing */
	double vad_start;   /* pending region start in seconds, -1 when none */
	int vad_used;       /* 0 = energy gate */

	/* speaker labels (diarization) */
	char diar_path[512];
	char speaker_path[512];
	float speaker_threshold;
	int labels_enabled;
	int diar_latency;
	pc_pk_speaker *speaker;
	pc_speaker_bank bank;
	int identity;
	char bank_path[600];
	char mode[48]; /* set once at setup, shown in the Status row */
	CRITICAL_SECTION bank_lock; /* the UI reads/renames while the worker matches */
	float last_identity_score;
	pc_roll sas_ring;   /* recent audio for streaming utterance embeddings */
	float *utt_buf;     /* per-utterance PCM slice handed to the encoder */
	pc_pk_diar *diar;
	pc_roll diar_ring;  /* recent audio for segmented diarization context */
	float *diar_buf;    /* slice of diar_ring handed to the model */
	pc_pk_sas *sas;
	int sas_mode;
	int speakers_seen;
	pc_speaker_map labels;
	char last_label[32];
	double last_label_start;
	double last_label_end;
	double covered_until; /* diarized audio already captioned, in seconds */

	/* streaming (cache-aware EOU) state */
	pc_pk_stream *stream;
	int streaming;
	int stream_caps;
	int stream_flushes_word;
	pc_stream_state stream_state;
	char partial[1024];
	char last_published[4096];
	char json[32768];

	/* async speaker attribution (streaming diarization + embedding) */
	int attr_active;
	volatile LONG attr_stop;
	HANDLE attr_thread;
	pc_pk_diar_stream *attr_diar;
	pc_ring *attr_pcm_ring;
	pc_roll attr_hist;
	CRITICAL_SECTION attr_seg_lock;
	pc_diar_segment attr_segs[ATTR_SEG_MAX];
	int attr_seg_count;
	pc_diar_segment attr_active_segs[ATTR_ACTIVE_MAX];
	int attr_active_count;
	CRITICAL_SECTION attr_job_lock;
	struct {
		float *pcm;
		size_t frames;
		int speaker;
	} attr_jobs[ATTR_JOB_MAX];
	int attr_job_count;
	int model_bank[PC_SPEAKER_MAX];
	int attr_failure_logged;
	volatile LONG main_inference;

	/* wake/coalesced UI publishing */
	HANDLE wake_event;
	pc_publisher *publisher;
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

	/* Called on every feed; only queue when the rendered text changed. */
	if (strcmp(text, w->last_published) == 0)
		return;
	snprintf(w->last_published, sizeof(w->last_published), "%s", text);
	pc_publisher_publish(w->publisher, text);
}

/* Maps a model speaker index to a stable "Speaker N" for this filter
 * instance; numbering follows first appearance, with no cross-session claim. */
static void speaker_label(pc_worker *w, int index, char *out, size_t len)
{
	int label = pc_speaker_map_label(&w->labels, index);

	out[0] = '\0';
	if (label > 0)
		snprintf(out, len, "Speaker %d", label);
}

/* One attributed utterance: prefixed with its label when labels are active,
 * extended into the previous line when it is the same speaker continuing
 * within 1.5 s, and written to the SRT with the same text as the caption. */
/* Copies an utterance's PCM out of a buffer holding [window_start, ...) into
 * utt_buf, so the encoder sees exactly that voice and nothing before it. */
static const float *slice_utterance(pc_worker *w, const float *window, double window_start,
				    double start, double stop, size_t *frames)
{
	uint64_t a, b, cap;

	if (!w->identity || !w->utt_buf || !window) {
		*frames = 0;
		return NULL;
	}

	a = (uint64_t)llround((start - window_start) * TARGET_RATE);
	b = (uint64_t)llround((stop - window_start) * TARGET_RATE);
	cap = (uint64_t)DIA_CONTEXT_SECONDS * TARGET_RATE;

	if (b > cap)
		b = cap;
	if (b <= a) {
		*frames = 0;
		return NULL;
	}

	*frames = (size_t)(b - a);
	memcpy(w->utt_buf, window + a, *frames * sizeof(float));
	return w->utt_buf;
}

static void emit_utterance(pc_worker *w, const char *text, int speaker, double start, double end,
			   const float *pcm, size_t frames)
{
	char label[PC_SPEAKER_NAME_LEN];
	char line[LINE_LEN];

	if (!text || !*text)
		return;

	label[0] = '\0';
	if (w->labels_enabled && w->diar && speaker >= 0) {
		int before = w->speakers_seen;

		/* Identity first: the label follows the voice, not the index the model
		 * happened to assign in this call. */
		if (w->identity) {
			float seconds = pcm && frames ? (float)frames / TARGET_RATE : 0.0f;

			/* Short utterances carry too little voice to enroll from; they
			 * borrow the binding learned from a longer one instead. */
			if (pcm && seconds >= MIN_EMBED_SECONDS) {
				float emb[PC_SPEAKER_DIM_MAX];
				char emb_err[256];
				int dim = pc_pk_speaker_embed(w->speaker, pcm, frames, emb,
							      PC_SPEAKER_DIM_MAX, emb_err,
							      sizeof(emb_err));

				if (dim > 0) {
					float score = 0.0f;
					int created = 0;
					int idx;

					EnterCriticalSection(&w->bank_lock);
					idx = pc_bank_identify(&w->bank, emb, dim,
							       w->speaker_threshold, &score, &created);
					if (idx >= 0) {
						w->last_identity_score = score;
						snprintf(label, sizeof(label), "%s",
							 w->bank.entries[idx].name);
						w->speakers_seen = w->bank.count;
					}
					LeaveCriticalSection(&w->bank_lock);

					if (idx >= 0 && created)
						PC_LOG_INFO("worker: enrolled %s (score %.2f, %.2fs)",
							    label, score, seconds);
				} else {
					PC_LOG_INFO("worker: embedding failed: %s", emb_err);
				}
			}

			/* Shorter than the embedding window: assume the same turn
			 * continues. Never borrow a model index, which can be renumbered
			 * and would attach someone else's name. */
			if (!label[0] && w->line_count > 0 && w->last_label[0] &&
			    start - w->last_label_end < PC_TURN_GAP_SECONDS)
				snprintf(label, sizeof(label), "%s", w->last_label);
		}
		if (!label[0])
			speaker_label(w, speaker, label, sizeof(label));
		if (w->speakers_seen < 2) {
			label[0] = '\0';
			set_status(w, "labels off: single speaker");
			if (before == 0)
				PC_LOG_INFO("worker: labels off: single speaker");
		} else if (before < 2) {
			PC_LOG_INFO("worker: speaker labels active (%d speakers)", w->speakers_seen);
		}
	}

	if (label[0] && w->line_count > 0 &&
	    pc_turn_continues(w->last_label, label, start - w->last_label_end)) {
		size_t used = strlen(w->lines[w->line_count - 1]);

		if (used + strlen(text) + 2 < LINE_LEN) {
			snprintf(w->lines[w->line_count - 1] + used, LINE_LEN - used, " %s", text);
			w->last_label_end = end;
			publish(w);
			return;
		}
	}

	if (label[0])
		snprintf(line, sizeof(line), "%s: %s", label, text);
	else
		snprintf(line, sizeof(line), "%s", text);

	push_line(w, line);
	snprintf(w->last_label, sizeof(w->last_label), "%s", label);
	w->last_label_start = start;
	w->last_label_end = end;
	if (w->srt)
		pc_srt_add(w->srt, start, end, line);
	publish(w);
}

static void emit_line_with_label(pc_worker *w, const char *text, const char *label, double start,
				double end)
{
	char line[LINE_LEN];
	const char *lab = label ? label : "";

	if (!text || !*text)
		return;
	if (lab[0] && w->line_count > 0 &&
	    pc_turn_continues(w->last_label, lab, start - w->last_label_end)) {
		size_t used = strlen(w->lines[w->line_count - 1]);

		if (used + strlen(text) + 2 < LINE_LEN) {
			snprintf(w->lines[w->line_count - 1] + used, LINE_LEN - used, " %s", text);
			w->last_label_end = end;
			publish(w);
			return;
		}
	}
	if (lab[0])
		snprintf(line, sizeof(line), "%s: %s", lab, text);
	else
		snprintf(line, sizeof(line), "%s", text);
	push_line(w, line);
	snprintf(w->last_label, sizeof(w->last_label), "%s", lab);
	w->last_label_start = start;
	w->last_label_end = end;
	if (w->srt)
		pc_srt_add(w->srt, start, end, line);
	publish(w);
}

static int attr_lookup_speaker(pc_worker *w, double start, double end)
{
	int speaker;

	if (!w || !w->attr_active)
		return -1;
	EnterCriticalSection(&w->attr_seg_lock);
	speaker = pc_attrib_pick_speaker(w->attr_segs, w->attr_seg_count, w->attr_active_segs,
					  w->attr_active_count, start, end);
	LeaveCriticalSection(&w->attr_seg_lock);
	return speaker;
}

static void attr_enqueue_embed(pc_worker *w, int speaker, double start, double end)
{
	uint64_t a, b;
	size_t frames;
	float *copy;

	if (!w || !w->identity || !w->attr_hist.data || speaker < 0 || speaker >= PC_SPEAKER_MAX)
		return;
	if (end - start < (double)MIN_EMBED_SECONDS)
		return;
	a = (uint64_t)llround(start * TARGET_RATE);
	b = (uint64_t)llround(end * TARGET_RATE);
	if (b <= a)
		return;
	if (b - a > (uint64_t)ATTR_HIST_SECONDS * TARGET_RATE)
		a = b - (uint64_t)ATTR_HIST_SECONDS * TARGET_RATE;
	frames = (size_t)(b - a);
	copy = malloc(frames * sizeof(float));
	if (!copy)
		return;
	frames = pc_roll_slice(&w->attr_hist, a, b, copy, frames);
	if (frames < (size_t)(MIN_EMBED_SECONDS * TARGET_RATE)) {
		free(copy);
		return;
	}
	if (!TryEnterCriticalSection(&w->attr_job_lock)) {
		free(copy);
		return;
	}
	if (w->attr_job_count < ATTR_JOB_MAX) {
		int i = w->attr_job_count++;

		w->attr_jobs[i].pcm = copy;
		w->attr_jobs[i].frames = frames;
		w->attr_jobs[i].speaker = speaker;
		copy = NULL;
	}
	LeaveCriticalSection(&w->attr_job_lock);
	free(copy);
}

static void attr_handle_embed(pc_worker *w, float *pcm, size_t frames, int speaker)
{
	float emb[PC_SPEAKER_DIM_MAX];
	char err[256] = {0};
	char name[PC_SPEAKER_NAME_LEN] = {0};
	int dim, idx = -1, created = 0;
	float score = 0.0f;

	if (!w || !w->speaker || !pcm || frames == 0) {
		free(pcm);
		return;
	}
	dim = pc_pk_speaker_embed(w->speaker, pcm, frames, emb, PC_SPEAKER_DIM_MAX, err, sizeof(err));
	free(pcm);
	if (dim <= 0) {
		PC_LOG_INFO("worker: embedding failed: %s", err[0] ? err : "unknown");
		return;
	}
	EnterCriticalSection(&w->bank_lock);
	idx = pc_bank_identify(&w->bank, emb, dim, w->speaker_threshold, &score, &created);
	if (idx >= 0) {
		if (speaker >= 0 && speaker < PC_SPEAKER_MAX)
			w->model_bank[speaker] = idx;
		w->last_identity_score = score;
		w->speakers_seen = w->bank.count;
		snprintf(name, sizeof(name), "%s", w->bank.entries[idx].name);
	}
	LeaveCriticalSection(&w->bank_lock);
	if (idx >= 0 && created)
		PC_LOG_INFO("worker: enrolled %s (score %.2f)", name, score);
}

static void attr_resolve_label(pc_worker *w, int speaker, double start, double end, char *label,
			       size_t label_len)
{
	int before = w->speakers_seen;

	label[0] = '\0';
	if (!w->labels_enabled || speaker < 0)
		return;
	if (w->identity) {
		int bank_idx = -1;

		EnterCriticalSection(&w->bank_lock);
		if (speaker < PC_SPEAKER_MAX)
			bank_idx = w->model_bank[speaker];
		if (bank_idx >= 0 && bank_idx < w->bank.count)
			snprintf(label, label_len, "%s", w->bank.entries[bank_idx].name);
		LeaveCriticalSection(&w->bank_lock);
		attr_enqueue_embed(w, speaker, start, end);
		if (!label[0] && w->line_count > 0 && w->last_label[0] &&
		    start - w->last_label_end < PC_TURN_GAP_SECONDS)
			snprintf(label, label_len, "%s", w->last_label);
	} else {
		int n = pc_speaker_map_label(&w->labels, speaker);

		if (n > 0)
			snprintf(label, label_len, "Speaker %d", n);
		w->speakers_seen = w->labels.count;
	}
	if (w->speakers_seen < 2) {
		label[0] = '\0';
		set_status(w, "labels off: single speaker");
		if (before == 0)
			PC_LOG_INFO("worker: labels off: single speaker");
	} else if (before < 2) {
		PC_LOG_INFO("worker: speaker labels active (%d speakers)", w->speakers_seen);
	}
}

static void emit_attributed_line(pc_worker *w, const char *text, double start, double end)
{
	char label[PC_SPEAKER_NAME_LEN] = {0};
	int speaker = -1;

	if (w->labels_enabled && w->attr_active) {
		speaker = attr_lookup_speaker(w, start, end);
		if (speaker >= 0)
			attr_resolve_label(w, speaker, start, end, label, sizeof(label));
	}
	emit_line_with_label(w, text, label, start, end);
}

static DWORD WINAPI attr_thread_main(LPVOID param)
{
	pc_worker *w = param;
	float *buf = malloc(2048 * sizeof(float));

	if (!buf)
		return 0;
	while (!InterlockedCompareExchange(&w->attr_stop, 0, 0)) {
		for (;;) {
			float *pcm = NULL;
			size_t frames = 0;
			int speaker = 0;

			EnterCriticalSection(&w->attr_job_lock);
			if (w->attr_job_count > 0) {
				pcm = w->attr_jobs[0].pcm;
				frames = w->attr_jobs[0].frames;
				speaker = w->attr_jobs[0].speaker;
				memmove(&w->attr_jobs[0], &w->attr_jobs[1],
					(size_t)(w->attr_job_count - 1) * sizeof(w->attr_jobs[0]));
				w->attr_job_count--;
			}
			LeaveCriticalSection(&w->attr_job_lock);
			if (!pcm)
				break;
			attr_handle_embed(w, pcm, frames, speaker);
		}
		{
			size_t got = pc_ring_read(w->attr_pcm_ring, buf, 2048);
			pc_diar_segment segs[32], active[ATTR_ACTIVE_MAX];
			int n = 0, na = 0, i;
			char err[256] = {0};

			if (!got) {
				Sleep(5);
				continue;
			}
			while (!InterlockedCompareExchange(&w->attr_stop, 0, 0) &&
			       InterlockedCompareExchange(&w->main_inference, 0, 0))
				Sleep(1);
			if (InterlockedCompareExchange(&w->attr_stop, 0, 0))
				break;
			if (pc_pk_diar_stream_feed(w->attr_diar, buf, got, 0, segs, 32, &n, err,
						   sizeof(err)) != 0) {
				if (!w->attr_failure_logged) {
					w->attr_failure_logged = 1;
					PC_LOG_INFO("worker: streaming diarization failed (%s); lines stay unlabelled",
						    err[0] ? err : "unknown");
				}
				Sleep(20);
				continue;
			}
			if (pc_pk_diar_stream_active(w->attr_diar, active, ATTR_ACTIVE_MAX, &na, err,
						     sizeof(err)) != 0)
				na = 0;
			EnterCriticalSection(&w->attr_seg_lock);
			if (n > 0) {
				int room = ATTR_SEG_MAX - w->attr_seg_count;
				if (n > room) {
					int drop = n - room;
					if (drop > w->attr_seg_count)
						drop = w->attr_seg_count;
					memmove(&w->attr_segs[0], &w->attr_segs[drop],
						(size_t)(w->attr_seg_count - drop) * sizeof(w->attr_segs[0]));
					w->attr_seg_count -= drop;
					room = ATTR_SEG_MAX - w->attr_seg_count;
				}
				for (i = 0; i < n && i < room; ++i)
					w->attr_segs[w->attr_seg_count++] = segs[i];
			}
			w->attr_active_count = na > ATTR_ACTIVE_MAX ? ATTR_ACTIVE_MAX : na;
			for (i = 0; i < w->attr_active_count; ++i)
				w->attr_active_segs[i] = active[i];
			LeaveCriticalSection(&w->attr_seg_lock);
		}
	}
	free(buf);
	return 0;
}

static void attr_shutdown(pc_worker *w)
{
	if (!w || !w->attr_active)
		return;
	InterlockedExchange(&w->attr_stop, 1);
	if (w->attr_thread) {
		WaitForSingleObject(w->attr_thread, 3000);
		CloseHandle(w->attr_thread);
		w->attr_thread = NULL;
	}
	EnterCriticalSection(&w->attr_job_lock);
	for (int i = 0; i < w->attr_job_count; ++i)
		free(w->attr_jobs[i].pcm);
	w->attr_job_count = 0;
	LeaveCriticalSection(&w->attr_job_lock);
	if (w->attr_diar) {
		pc_pk_diar_stream_close(w->attr_diar);
		w->attr_diar = NULL;
	}
	if (w->attr_pcm_ring) {
		pc_ring_destroy(w->attr_pcm_ring);
		w->attr_pcm_ring = NULL;
	}
	pc_roll_free(&w->attr_hist);
	DeleteCriticalSection(&w->attr_seg_lock);
	DeleteCriticalSection(&w->attr_job_lock);
	w->attr_active = 0;
}

static int attr_start(pc_worker *w)
{
	char err[256] = {0};

	if (!w->labels_enabled || !w->diar)
		return 0;
	w->attr_diar = pc_pk_diar_stream_open(w->diar, w->diar_latency, err, sizeof(err));
	if (!w->attr_diar) {
		PC_LOG_INFO("worker: streaming diarization unavailable (%s); using legacy labels",
			    err[0] ? err : "unsupported runtime");
		return 0;
	}
	InitializeCriticalSection(&w->attr_seg_lock);
	InitializeCriticalSection(&w->attr_job_lock);
	w->attr_active = 1;
	InterlockedExchange(&w->attr_stop, 0);
	w->attr_seg_count = 0;
	w->attr_active_count = 0;
	w->attr_job_count = 0;
	w->attr_failure_logged = 0;
	for (int i = 0; i < PC_SPEAKER_MAX; ++i)
		w->model_bank[i] = -1;
	w->attr_pcm_ring = pc_ring_create(ATTR_PCM_CAPACITY);
	if (!w->attr_pcm_ring ||
	    pc_roll_init(&w->attr_hist, (size_t)ATTR_HIST_SECONDS * TARGET_RATE) != 0) {
		PC_LOG_INFO("worker: out of memory for attribution buffers; using legacy labels");
		attr_shutdown(w);
		return 0;
	}
	w->attr_thread = CreateThread(NULL, 0, attr_thread_main, w, 0, NULL);
	if (!w->attr_thread) {
		PC_LOG_INFO("worker: could not start attribution thread; using legacy labels");
		attr_shutdown(w);
		return 0;
	}
	PC_LOG_INFO("worker: async attribution active (streaming diarization, latency %d)",
		    w->diar_latency);
	return 1;
}

/* Opens the speaker encoder and loads the persisted bank. Failure is not fatal:
 * labels fall back to the diarization index, and the status says so. */
static void identity_open(pc_worker *w)
{
	char err[256] = {0};
	char dir[512];
	const char *family, *identity;

	if (!w->labels_enabled)
		return;

	if (w->speaker_path[0])
		w->speaker = pc_pk_speaker_open(w->library, w->speaker_path, NULL, err, sizeof(err));
	else
		w->speaker = pc_pk_speaker_open(w->library, w->model, "voice", err, sizeof(err));

	if (!w->speaker) {
		PC_LOG_INFO("worker: labels in index mode (no speaker encoder: %s)",
			    err[0] ? err : "none configured");
		set_status(w, "labels: index mode");
		return;
	}

	family = pc_pk_speaker_family(w->speaker);
	identity = pc_pk_speaker_identity(w->speaker);
	pc_bank_init(&w->bank);
	pc_config_dir(dir, sizeof(dir));
	snprintf(w->bank_path, sizeof(w->bank_path), "%s\\speakers.json", dir);

	{
		int loaded = pc_bank_load(&w->bank, w->bank_path, family, identity, err, sizeof(err));

		if (loaded < 0) {
			/* First run: give the bank the fingerprint it will be saved
			 * with, otherwise the file would be written untagged. */
			snprintf(w->bank.family, sizeof(w->bank.family), "%s", family);
			snprintf(w->bank.identity, sizeof(w->bank.identity), "%s", identity);
			PC_LOG_INFO("worker: no saved speaker bank (%s)", w->bank_path);
		} else if (loaded == 1) {
			PC_LOG_INFO("worker: speaker bank warning: %s", err);
		} else {
			PC_LOG_INFO("worker: speaker bank loaded (%d voices, %s)", w->bank.count,
				    family);
		}
	}

	w->utt_buf = malloc((size_t)DIA_CONTEXT_SECONDS * TARGET_RATE * sizeof(float));
	if (!w->utt_buf) {
		PC_LOG_INFO("worker: out of memory for the identity buffer; index mode");
		pc_pk_speaker_close(w->speaker);
		w->speaker = NULL;
		set_status(w, "labels: index mode (out of memory)");
		return;
	}

	w->identity = 1;
	PC_LOG_INFO("worker: speaker identity active (%s, threshold %.2f)",
		    family[0] ? family : "encoder", w->speaker_threshold);
	set_status(w, "labels: voice identity");
}

static void diar_open(pc_worker *w)
{
	char err[256] = {0};

	if (!w->labels_enabled)
		return;

	if (w->diar_path[0])
		w->diar = pc_pk_diar_open(w->library, w->diar_path, NULL, err, sizeof(err));
	else
		w->diar = pc_pk_diar_open(w->library, w->model, "diar", err, sizeof(err));

	if (!w->diar) {
		PC_LOG_INFO("worker: speaker labels off (%s): %s",
			    w->diar_path[0] ? "explicit model" : "bundle component 'diar'",
			    err[0] ? err : "no model");
		set_status(w, "labels off: %s", err[0] ? err : "no diarization model");
		return;
	}

	PC_LOG_INFO("worker: diarization loaded (%s)",
		    w->diar_path[0] ? w->diar_path : "bundle component 'diar'");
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

	if (w->labels_enabled && w->diar && !w->attr_active) {
		char json[8192];
		pc_utterance utts[16];
		int speakers = 0;
		int n;

		/* Diarizing a single short segment makes every voice index 0, so give
		 * the model the recent context and emit only what overlaps this
		 * segment. Indices then stay stable across a conversation. */
		if (w->diar_ring.data) {
			uint64_t end = (uint64_t)llround((w->seg_start_s +
							  (double)w->seg_len / TARGET_RATE) *
							 TARGET_RATE);
			uint64_t want = (uint64_t)DIA_CONTEXT_SECONDS * TARGET_RATE;
			uint64_t begin = end > want ? end - want : 0;
			size_t frames = w->diar_buf ? pc_roll_slice(&w->diar_ring, begin, end,
								    w->diar_buf,
								    (size_t)DIA_CONTEXT_SECONDS *
									    TARGET_RATE)
						    : 0;
			double window_start = (double)begin / TARGET_RATE;

			if (frames > 0) {
				if (pc_pk_transcribe_diarized_json(w->pk, w->diar, w->diar_buf,
								   frames, TARGET_RATE, json,
								   sizeof(json), err,
								   sizeof(err)) == 0) {
					n = pc_utt_parse(json, utts, 16, &speakers);
					if (n > 0) {
						int i, emitted = 0;

						(void)speakers;
						for (i = 0; i < n; ++i) {
							double start = window_start + utts[i].start;
							double stop = window_start + utts[i].end;

							/* The window overlaps previous audio; only emit
							 * utterances that begin after what we have already
							 * captioned, or the context duplicates every line. */
							if (start < w->covered_until - 0.05)
								continue;
							{
								size_t frames = 0;
								const float *pcm = slice_utterance(
									w, w->diar_buf, window_start,
									start, stop, &frames);

								emit_utterance(w, utts[i].text,
									       utts[i].speaker, start,
									       stop, pcm, frames);
							}
							if (stop > w->covered_until)
								w->covered_until = stop;
							emitted++;
						}
						/* The call succeeded, so this segment is
						 * authoritative: emit what is new and do not fall
						 * back to an unlabelled plain transcription. */
						if (emitted > 0) {
							w->transcribed++;
							set_status(w, "labels (%d speaker%s, last %.2f)",
								   w->speakers_seen,
								   w->speakers_seen == 1 ? "" : "s",
								   w->last_identity_score);
						}
						w->seg_len = 0;
						return;
					}
				} else {
					PC_LOG_INFO("worker: diarized transcription failed: %s",
						    err);
				}
			}
		}
	}

	text[0] = '\0';
	if (pc_pk_transcribe(w->pk, w->segment, w->seg_len, TARGET_RATE, w->language, text,
			     sizeof(text), err, sizeof(err)) == 0) {
		if (*text) {
			double start = w->seg_start_s;
			double end = w->seg_start_s + (double)w->seg_len / TARGET_RATE;

			w->transcribed++;
			if (w->labels_enabled && w->diar && w->attr_active)
				emit_attributed_line(w, text, start, end);
			else
				emit_line_with_label(w, text, "", start, end);
			PC_LOG_INFO("worker: transcribed %.2fs -> %s", (double)w->seg_len / TARGET_RATE, text);
		}
		set_status(w, "listening (%llu lines)", (unsigned long long)w->transcribed);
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
/* VAD-driven segmentation                                                    */
/* ------------------------------------------------------------------------- */

/* Keeps the last VAD_WINDOW_SECONDS of resampled audio. Events arrive late and
 * may point at audio already delivered, so segmentation reads from here rather
 * than from "now". */
static void transcribe_region(pc_worker *w, uint64_t start, uint64_t end)
{
	uint64_t base = pc_roll_base(&w->vad_ring);
	size_t n;

	if (end <= start)
		return;
	if (start < base)
		start = base;

	n = pc_roll_slice(&w->vad_ring, start, end, w->segment, w->seg_cap);
	if (!n)
		return;

	w->seg_len = n;
	w->seg_start_s = (double)start / TARGET_RATE;
	transcribe_segment(w);
	w->seg_len = 0;
}

/* A region between VAD start and end events. Short blips are dropped; long
 * turns are cut at the configured maximum so captions keep moving. */
static void vad_emit(pc_worker *w, double start_s, double end_s)
{
	uint64_t start = (uint64_t)llround(start_s * TARGET_RATE);
	uint64_t end = (uint64_t)llround(end_s * TARGET_RATE);
	uint64_t max = (uint64_t)w->segment_max;

	if (end <= start)
		return;
	if (end - start < MIN_SPEECH_SAMPLES) {
		PC_LOG_INFO("worker: VAD dropped a %.0f ms region (minimum is %d ms)",
			    1000.0 * (end_s - start_s), (int)(MIN_SPEECH_SAMPLES * 1000 / TARGET_RATE));
		return;
	}

	while (end - start > max) {
		transcribe_region(w, start, start + max);
		start += max;
	}
	transcribe_region(w, start, end);
}

static void vad_open(pc_worker *w)
{
	char err[256] = {0};

	if (w->vad_path[0]) {
		snprintf(w->vad_source, sizeof(w->vad_source), "explicit %s", w->vad_path);
		w->vad = pc_pk_vad_open(w->library, w->vad_path, NULL, err, sizeof(err));
	} else {
		/* A plain ASR model has no `vad` component; the open fails cleanly and
		 * the gas stays on the energy gate. */
		snprintf(w->vad_source, sizeof(w->vad_source), "bundle component 'vad'");
		w->vad = pc_pk_vad_open(w->library, w->model, "vad", err, sizeof(err));
	}

	if (!w->vad) {
		PC_LOG_INFO("worker: VAD unavailable (%s): %s; using the energy gate",
			    w->vad_source, err[0] ? err : "no model");
		set_status(w, "VAD unavailable; energy gate");
		return;
	}

	if (pc_roll_init(&w->vad_ring, (size_t)VAD_WINDOW_SECONDS * TARGET_RATE) != 0) {
		PC_LOG_INFO("worker: out of memory for the VAD window; energy gate");
		pc_pk_vad_close(w->vad);
		w->vad = NULL;
		return;
	}

	w->vad_start = -1.0;
	w->vad_used = 1;
	PC_LOG_INFO("worker: VAD active (%s), %d s window", w->vad_source, VAD_WINDOW_SECONDS);
	set_status(w, "VAD: %s", w->vad_source);
}

static void vad_process(pc_worker *w, const float *data, size_t n)
{
	char err[256];
	pc_vad_event events[32];
	double frame_sec = 0.0;
	int count, i;

	pc_roll_append(&w->vad_ring, data, n);

	if (pc_pk_vad_feed(w->vad, data, n, w->json, sizeof(w->json), err, sizeof(err)) != 0) {
		PC_LOG_INFO("worker: VAD feed failed: %s; using the energy gate from now on", err);
		pc_pk_vad_close(w->vad);
		w->vad = NULL;
		pc_roll_free(&w->vad_ring);
		set_status(w, "VAD failed; energy gate");
		return;
	}

	count = pc_vad_parse(w->json, events, 32, &frame_sec);
	for (i = 0; i < count; ++i) {
		if (events[i].type == PC_VAD_START) {
			w->vad_start = events[i].time;
		} else if (events[i].type == PC_VAD_END) {
			double start = w->vad_start >= 0.0 ? w->vad_start
							   : events[i].time - 1.0;
			vad_emit(w, start, events[i].time);
			w->vad_start = -1.0;
		}
	}

	/* Continuous speech without a pause: cut at the maximum length. */
	if (w->vad_start >= 0.0) {
		double now = (double)w->vad_ring.total / TARGET_RATE;
		double max = (double)w->segment_max / TARGET_RATE;

		if (now - w->vad_start >= max) {
			vad_emit(w, w->vad_start, w->vad_start + max);
			w->vad_start += max;
		}
	}
}

/* ------------------------------------------------------------------------- */
/* streaming (cache-aware EOU) helpers                                       */
/* ------------------------------------------------------------------------- */
static void streaming_commit_line(pc_worker *w, const char *text, double start, double end)
{
	if (!text || !*text)
		return;
	if (w->labels_enabled && w->diar && w->attr_active)
		emit_attributed_line(w, text, start, end);
	else
		emit_line_with_label(w, text, "", start, end);
	w->transcribed++;
	PC_LOG_INFO("worker: committed -> %s", text);
}

static void streaming_publish(pc_worker *w)
{
	pc_stream_state_partial(&w->stream_state, w->partial, sizeof(w->partial));
	publish(w);
}

static void stream_warmup(pc_worker *w)
{
	float zeros[STREAM_WARMUP_FRAMES] = {0};
	char err[256] = {0};
	int i, ok = 1;

	if (!w->stream)
		return;
	set_status(w, "warming up");
	for (i = 0; i < STREAM_WARMUP_STEPS; ++i) {
		if (pc_pk_stream_feed(w->stream, zeros, STREAM_WARMUP_FRAMES, w->json,
				      sizeof(w->json), err, sizeof(err)) != 0) {
			PC_LOG_INFO("worker: stream warm-up feed failed: %s",
				    err[0] ? err : "unknown");
			ok = 0;
			break;
		}
	}
	if (ok && pc_pk_stream_reset(w->stream) == 0) {
		PC_LOG_INFO("worker: stream warm-up complete");
		return;
	}
	if (ok)
		PC_LOG_INFO("worker: stream reset unavailable; reopening stream after warm-up");
	pc_pk_stream_close(w->stream);
	w->stream = pc_pk_stream_open(w->pk, w->language);
	if (!w->stream) {
		PC_LOG_INFO("worker: could not reopen stream after warm-up; falling back to segmented mode");
		w->streaming = 0;
	} else {
		PC_LOG_INFO("worker: stream warm-up complete (fresh stream)");
	}
}

static void notify_pane(pc_worker *w)
{
	if (w->notify)
		w->notify(w->notify_user);
}

static DWORD WINAPI worker_main(LPVOID param)
{
	pc_worker *w = param;
	struct resample_info src = {0}, dst = {0};
	size_t max_out;

	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);

	w->pk = pc_pk_open_device(w->library, w->model,
				  w->component[0] ? w->component : NULL, w->device,
				  w->allow_device_reset, w->status, sizeof(w->status));
	if (!w->pk) {
		PC_LOG_INFO("worker: %s", w->status);
		notify_pane(w);
		return 0;
	}

	snprintf(w->active_device, sizeof(w->active_device), "%s", pc_pk_active_device(w->pk));
	set_status(w, "model loaded");
	PC_LOG_INFO("worker: model loaded (abi %d, %s, device=%s)", pc_pk_abi(w->pk), w->model,
		    w->active_device);

	w->stream = pc_pk_stream_open(w->pk, w->language);
	w->streaming = w->stream != NULL;
	w->stream_caps = pc_pk_stream_caps(w->pk);
	w->stream_flushes_word = (w->stream_caps & PC_PK_STREAM_CAP_EOU_FLUSHES_WORD) != 0;
	if (w->streaming) {
		PC_LOG_INFO("worker: streaming caps=0x%x eou_word_flush=%d", w->stream_caps,
			    w->stream_flushes_word);
		stream_warmup(w);
		if (w->streaming) {
			pc_stream_state_init(&w->stream_state, w->stream_flushes_word);
			set_status(w, "waiting for speech");
			PC_LOG_INFO("worker: streaming session opened (cache-aware EOU model)");
		}
	} else {
		PC_LOG_INFO("worker: model is not cache-aware; segmented mode");
	}

	diar_open(w);
	identity_open(w);
	attr_start(w);

	/* Older runtimes without the streaming diarization API fall back to SAS
	 * (streaming) or combined transcribe+diarize (segmented); with the async
	 * attribution path the EOU text stream stays active and labels resolve
	 * asynchronously. */
	if (w->labels_enabled && w->diar && w->streaming && !w->attr_active) {
		char err[256] = {0};

		pc_pk_stream_close(w->stream);
		w->stream = NULL;
		w->streaming = 0;

		w->sas = pc_pk_sas_open(w->pk, w->diar, w->diar_latency, err, sizeof(err));
		if (w->sas) {
			w->sas_mode = 1;
			pc_roll_init(&w->sas_ring, (size_t)VAD_WINDOW_SECONDS * TARGET_RATE);
			set_status(w, "waiting for speech");
			PC_LOG_INFO("worker: speaker-attributed streaming opened (latency %d)",
				    w->diar_latency);
		} else {
			PC_LOG_INFO("worker: attributed streaming failed (%s); "
				    "using the EOU stream without labels", err);
			w->labels_enabled = 0;
			w->stream = pc_pk_stream_open(w->pk, w->language);
			w->streaming = w->stream != NULL;
			set_status(w, "labels off: %s", err[0] ? err : "attribution failed");
		}
	}

	/* VAD only drives segmentation of plain audio; the EOU stream has its own
	 * boundaries and the attributed stream does its own segmentation. */
	if (!w->streaming && !w->sas_mode)
		vad_open(w);

	src.samples_per_sec = (uint32_t)w->source_rate;
	src.format = AUDIO_FORMAT_FLOAT;
	src.speakers = SPEAKERS_MONO;
	dst.samples_per_sec = TARGET_RATE;
	dst.format = AUDIO_FORMAT_FLOAT;
	dst.speakers = SPEAKERS_MONO;
	w->resampler = audio_resampler_create(&dst, &src);
	if (!w->resampler) {
		set_status(w, "could not create the 16 kHz resampler");
		attr_shutdown(w);
		notify_pane(w);
		return 0;
	}

	if (w->labels_enabled && w->diar && !w->attr_active) {
		pc_roll_init(&w->diar_ring, (size_t)DIA_CONTEXT_SECONDS * TARGET_RATE);
		w->diar_buf = malloc((size_t)DIA_CONTEXT_SECONDS * TARGET_RATE * sizeof(float));
	}

	max_out = (READ_CHUNK * TARGET_RATE) / (w->source_rate > 0 ? w->source_rate : 48000) + 64;
	w->in_buf = malloc(READ_CHUNK * sizeof(float));
	w->seg_cap = SEGMENT_MAX;
	w->segment = malloc(SEGMENT_MAX * sizeof(float));
	if (!w->in_buf || !w->segment) {
		set_status(w, "out of memory");
		attr_shutdown(w);
		notify_pane(w);
		return 0;
	}
	(void)max_out;

	{
		size_t before = pc_ring_available(w->ring);
		size_t keep = (size_t)((double)w->source_rate * STARTUP_KEEP_SECONDS);

		pc_ring_keep_latest(w->ring, keep);
		if (before > pc_ring_available(w->ring))
			PC_LOG_INFO("worker: trimmed startup audio backlog %llu -> %llu frames",
				    (unsigned long long)before,
				    (unsigned long long)pc_ring_available(w->ring));
	}

	if (w->sas_mode)
		snprintf(w->mode, sizeof(w->mode), "speaker-attributed streaming");
	else if (w->streaming)
		snprintf(w->mode, sizeof(w->mode), "%s",
			 (w->labels_enabled && w->diar && w->attr_active)
				 ? "streaming (EOU) + labels"
				 : "streaming (EOU)");
	else
		snprintf(w->mode, sizeof(w->mode), "segmented%s%s", w->vad ? " + VAD" : "",
			 (w->labels_enabled && w->diar) ? " + labels" : "");

	/* Let an open properties pane pick up the actual loaded device and mode. */
	notify_pane(w);

	while (!InterlockedCompareExchange(&w->stop, 0, 0)) {
		uint32_t got;
		uint32_t out_frames = READ_CHUNK; /* capacity hint; set to actual below */
		uint64_t ts = 0;
		uint8_t *planes[MAX_AV_PLANES] = {0};
		const uint8_t *in_ptr = (const uint8_t *)w->in_buf;

		got = (uint32_t)pc_ring_read(w->ring, w->in_buf, READ_CHUNK);
		if (!got) {
			if (w->wake_event)
				WaitForSingleObject(w->wake_event, 50);
			else
				Sleep(1);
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
		if (w->attr_active) {
			if (w->attr_hist.data)
				pc_roll_append(&w->attr_hist, (const float *)planes[0], out_frames);
			if (w->attr_pcm_ring) {
				size_t accepted = pc_ring_write(w->attr_pcm_ring,
								(const float *)planes[0], out_frames);
				if (accepted < out_frames && !w->attr_failure_logged) {
					w->attr_failure_logged = 1;
					PC_LOG_INFO("worker: attribution audio queue full; diarization is falling behind");
				}
			}
		}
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
				    (unsigned long long)(w->frames_out / TARGET_RATE),
				    w->stream_state.word_count,
				    (unsigned long long)w->transcribed,
				    (unsigned long long)pc_ring_dropped(w->ring),
				    (unsigned long long)(idle_ms / 1000));
			/* A quiet source looks identical to a stuck plugin from the
			 * outside, so say which one it is. */
			if (idle_ms > 3000)
				set_status(w, "no audio from source for %llus",
					   (unsigned long long)(idle_ms / 1000));
		}

		if (w->sas_mode) {
			char err[256] = {0};

			if (w->sas_ring.data)
				pc_roll_append(&w->sas_ring, (const float *)planes[0], out_frames);

			if (pc_pk_sas_feed(w->sas, (const float *)planes[0], out_frames, 0,
					   w->json, sizeof(w->json), err, sizeof(err)) == 0) {
				pc_utterance utts[16];
				int speakers = 0;
				int n = pc_utt_parse(w->json, utts, 16, &speakers);
				int i;

				/* The document's "speakers" field is the model's capacity,
				 * not the number of voices observed, so the label gate uses
				 * the distinct indices actually seen. */
				(void)speakers;
				for (i = 0; i < n; ++i) {
					size_t frames = 0;
					const float *pcm = NULL;

					if (w->identity && w->utt_buf) {
						uint64_t a = (uint64_t)llround(utts[i].start *
									      TARGET_RATE);
						uint64_t b = (uint64_t)llround(utts[i].end *
									      TARGET_RATE);

						frames = pc_roll_slice(
							&w->sas_ring, a, b, w->utt_buf,
							(size_t)DIA_CONTEXT_SECONDS * TARGET_RATE);
						pcm = frames ? w->utt_buf : NULL;
					}
					emit_utterance(w, utts[i].text, utts[i].speaker,
						       utts[i].start, utts[i].end, pcm, frames);
				}
				if (w->identity && n > 0)
					set_status(w, "labels (%d speaker%s, last %.2f)",
						   w->speakers_seen,
						   w->speakers_seen == 1 ? "" : "s",
						   w->last_identity_score);
			} else {
				set_status(w, "%s", err);
			}
		} else if (w->streaming) {
			const float *pcm = (const float *)planes[0];
			size_t off = 0;

			while (off < out_frames) {
				size_t take = out_frames - off;
				char err[256] = {0};
				char line[2048];
				double start = 0.0, end = 0.0;
				int rc;

				if (take > STREAM_FEED_FRAMES)
					take = STREAM_FEED_FRAMES;
				InterlockedExchange(&w->main_inference, 1);
				rc = pc_pk_stream_feed(w->stream, pcm + off, take, w->json,
						       sizeof(w->json), err, sizeof(err));
				InterlockedExchange(&w->main_inference, 0);
				off += take;
				if (rc != 0) {
					set_status(w, "%s", err);
					break;
				}
				{
					double now = (double)w->frames_out / TARGET_RATE;

					pc_stream_state_feed(&w->stream_state, w->json, now);
					while (pc_stream_state_take_eou_line(&w->stream_state, line,
									    sizeof(line), &start, &end))
						streaming_commit_line(w, line, start, end);
					while (pc_stream_state_take_max_line(&w->stream_state, now,
									    w->segment_max / TARGET_RATE,
									    line, sizeof(line), &start, &end))
						streaming_commit_line(w, line, start, end);
					streaming_publish(w);
				}
			}
		} else {
			if (w->diar_ring.data)
				pc_roll_append(&w->diar_ring, (const float *)planes[0], out_frames);
			if (w->vad)
				vad_process(w, (const float *)planes[0], out_frames);
			else
				feed(w, (const float *)planes[0], out_frames);
		}
	}

	if (w->sas_mode) {
		char err[256] = {0};
		float silence = 0.0f;

		if (pc_pk_sas_feed(w->sas, &silence, 0, 1, w->json, sizeof(w->json), err,
				   sizeof(err)) == 0) {
			pc_utterance utts[16];
			int speakers = 0;
			int n = pc_utt_parse(w->json, utts, 16, &speakers);
			int i;

			(void)speakers;
			for (i = 0; i < n; ++i) {
				size_t frames = 0;
				const float *pcm = NULL;

				if (w->identity && w->utt_buf) {
					uint64_t a = (uint64_t)llround(utts[i].start * TARGET_RATE);
					uint64_t b = (uint64_t)llround(utts[i].end * TARGET_RATE);

					frames = pc_roll_slice(&w->sas_ring, a, b, w->utt_buf,
							       (size_t)DIA_CONTEXT_SECONDS *
								       TARGET_RATE);
					pcm = frames ? w->utt_buf : NULL;
				}
				emit_utterance(w, utts[i].text, utts[i].speaker, utts[i].start,
					       utts[i].end, pcm, frames);
			}
		}
		pc_pk_sas_close(w->sas);
		w->sas = NULL;
	}

	if (w->streaming) {
		char err[256] = {0};
		char line[2048];
		double start = 0.0, end = 0.0;
		double now = (double)w->frames_out / TARGET_RATE;

		if (pc_pk_stream_finalize(w->stream, w->json, sizeof(w->json), err, sizeof(err)) == 0) {
			pc_stream_state_feed(&w->stream_state, w->json, now);
			while (pc_stream_state_take_eou_line(&w->stream_state, line, sizeof(line),
							     &start, &end))
				streaming_commit_line(w, line, start, end);
			if (pc_stream_state_take_final_line(&w->stream_state, now, line, sizeof(line),
							   &start, &end))
				streaming_commit_line(w, line, start, end);
			streaming_publish(w);
		}
		pc_pk_stream_close(w->stream);
		w->stream = NULL;
	} else if (w->vad) {
		/* Flush a turn still open when the filter is deactivated. */
		double now = (double)w->vad_ring.total / TARGET_RATE;

		if (w->vad_start >= 0.0)
			vad_emit(w, w->vad_start, now > w->vad_start ? now : w->vad_start);
		pc_pk_vad_close(w->vad);
		w->vad = NULL;
		pc_roll_free(&w->vad_ring);
	} else if (w->seg_len >= MIN_SPEECH_SAMPLES) {
		transcribe_segment(w);
	}

	attr_shutdown(w);
	if (w->diar) {
		pc_pk_diar_close(w->diar);
		w->diar = NULL;
	}
	if (w->identity) {
		if (pc_bank_save(&w->bank, w->bank_path) == 0)
			PC_LOG_INFO("worker: speaker bank saved (%d voices)", w->bank.count);
		pc_pk_speaker_close(w->speaker);
		w->speaker = NULL;
	}
	pc_roll_free(&w->sas_ring);
	pc_roll_free(&w->diar_ring);
	free(w->diar_buf);
	w->diar_buf = NULL;

	return 0;
}

pc_worker *pc_worker_start(pc_ring *ring, int source_rate, const pc_worker_config *config)
{
	pc_worker *w = calloc(1, sizeof(*w));
	int lines, max_segment_seconds;

	if (!w || !config)
		return NULL;

	lines = config->lines;
	max_segment_seconds = config->max_segment_seconds;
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

	InitializeCriticalSection(&w->bank_lock);
	w->ring = ring;
	w->source_rate = source_rate > 0 ? source_rate : 48000;

	/* A restarted worker must not replay audio buffered for the previous
	 * model (up to the ring's ~5 s capacity). Drop the stale backlog before
	 * the new worker starts; audio arriving during model load is kept. */
	pc_ring_discard(ring);
	snprintf(w->library, sizeof(w->library), "%s",
		 config->library_path ? config->library_path : "");
	snprintf(w->model, sizeof(w->model), "%s",
		 config->model_path ? config->model_path : "");
	snprintf(w->component, sizeof(w->component), "%s",
		 config->component ? config->component : "");
	snprintf(w->language, sizeof(w->language), "%s", config->language ? config->language : "");
	snprintf(w->device, sizeof(w->device), "%s", config->device ? config->device : "");
	w->allow_device_reset = config->allow_device_reset;
	w->notify = config->notify;
	w->notify_user = config->notify_user;
	w->wake_event = (HANDLE)config->wake_event;
	snprintf(w->text_name, sizeof(w->text_name), "%s",
		 config->text_name ? config->text_name : "");
	snprintf(w->srt_path, sizeof(w->srt_path), "%s", config->srt_path ? config->srt_path : "");
	snprintf(w->vad_path, sizeof(w->vad_path), "%s", config->vad_path ? config->vad_path : "");
	snprintf(w->diar_path, sizeof(w->diar_path), "%s",
		 config->diar_path ? config->diar_path : "");
	snprintf(w->speaker_path, sizeof(w->speaker_path), "%s",
		 config->speaker_path ? config->speaker_path : "");
	w->speaker_threshold = config->speaker_threshold > 0.0f ? config->speaker_threshold : 0.45f;
	w->labels_enabled = config->labels_enabled;
	w->diar_latency = config->diar_latency;
	w->srt_offset = config->srt_offset_s;
	if (w->srt_path[0]) {
		w->srt = pc_srt_open(w->srt_path, w->srt_offset);
		if (w->srt)
			PC_LOG_INFO("worker: writing subtitles to %s", w->srt_path);
		else
			PC_LOG_INFO("worker: could not open %s for writing", w->srt_path);
	}
	w->publisher = pc_publisher_create(w->text_name);
	set_status(w, "starting");

	InterlockedIncrement(&g_active_workers);
	w->thread = CreateThread(NULL, 0, worker_main, w, 0, NULL);
	if (!w->thread) {
		InterlockedDecrement(&g_active_workers);
		pc_publisher_destroy(w->publisher);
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
	if (w->wake_event)
		SetEvent(w->wake_event);
	if (w->thread) {
		WaitForSingleObject(w->thread, 5000);
		CloseHandle(w->thread);
	}
	attr_shutdown(w);
	if (w->publisher) {
		pc_publisher_destroy(w->publisher);
		w->publisher = NULL;
	}

	pc_pk_close(w->pk);
	pc_srt_close(w->srt);
	DeleteCriticalSection(&w->bank_lock);
	if (w->resampler)
		audio_resampler_destroy(w->resampler);
	free(w->in_buf);
	free(w->segment);
	free(w->diar_buf);
	free(w->utt_buf);
	InterlockedDecrement(&g_active_workers);
	free(w);
}

const char *pc_worker_status(const pc_worker *w)
{
	return w ? w->status : "";
}

const char *pc_worker_device(const pc_worker *w)
{
	return (w && w->active_device[0]) ? w->active_device : "";
}

int pc_worker_active_count(void)
{
	return (int)InterlockedCompareExchange(&g_active_workers, 0, 0);
}

/* The mode the worker settled into (streaming, segmented + VAD + labels, ...). */
const char *pc_worker_mode(const pc_worker *w)
{
	return w && w->mode[0] ? w->mode : "starting";
}

/* --- speaker bank access for the properties pane ------------------------ */

int pc_worker_speaker_count(pc_worker *w)
{
	int count;

	if (!w || !w->identity)
		return 0;
	EnterCriticalSection(&w->bank_lock);
	count = w->bank.count;
	LeaveCriticalSection(&w->bank_lock);
	return count;
}

int pc_worker_speaker_info(pc_worker *w, int index, char *name, size_t name_len, int *samples,
			   float *score)
{
	int ok = -1;

	if (!w || !w->identity)
		return -1;
	EnterCriticalSection(&w->bank_lock);
	if (index >= 0 && index < w->bank.count) {
		snprintf(name, name_len, "%s", w->bank.entries[index].name);
		if (samples)
			*samples = w->bank.entries[index].samples;
		if (score)
			*score = w->bank.entries[index].last_score;
		ok = 0;
	}
	LeaveCriticalSection(&w->bank_lock);
	return ok;
}

int pc_worker_speaker_rename(pc_worker *w, int index, const char *name)
{
	int rc = -1;

	if (!w || !w->identity)
		return -1;
	EnterCriticalSection(&w->bank_lock);
	if (pc_bank_rename(&w->bank, index, name) == 0) {
		pc_bank_save(&w->bank, w->bank_path);
		rc = 0;
	}
	LeaveCriticalSection(&w->bank_lock);
	return rc;
}

int pc_worker_speaker_merge(pc_worker *w, int source, int target)
{
	int rc = -1;

	if (!w || !w->identity)
		return -1;
	EnterCriticalSection(&w->bank_lock);
	if (pc_bank_merge(&w->bank, source, target) == 0) {
		int target_new = target < source ? target : target - 1;

		for (int i = 0; i < PC_SPEAKER_MAX; ++i) {
			int m = w->model_bank[i];

			if (m == source)
				m = target_new;
			else if (source < m)
				m--;
			w->model_bank[i] = m;
		}
		pc_bank_save(&w->bank, w->bank_path);
		w->speakers_seen = w->bank.count;
		rc = 0;
	}
	LeaveCriticalSection(&w->bank_lock);
	return rc;
}
