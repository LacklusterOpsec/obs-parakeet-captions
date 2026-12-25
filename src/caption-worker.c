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
#include "attrib-parse.h"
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
#define STREAM_EOU_GRACE_SECONDS 1.2 /* max wait for a trailing word after <EOU> */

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

			/* Short utterances carry too little voice to enrol from; they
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

	if (w->labels_enabled && w->diar) {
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
			w->transcribed++;
			if (w->srt)
				pc_srt_add(w->srt, w->seg_start_s,
					   w->seg_start_s + (double)w->seg_len / TARGET_RATE, text);
			push_line(w, text);
			publish(w);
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
	double now = (double)w->frames_out / TARGET_RATE;
	int grace_expired = now >= (double)w->boundary + STREAM_EOU_GRACE_SECONDS;

	if (!w->have_boundary)
		return;

	for (split = 0; split < w->word_count; ++split) {
		if (w->words[split].end > w->boundary)
			break;
	}
	/* If no word past the boundary has arrived yet, normally wait so a
	 * trailing word still finalized by the decoder stays on this line. After
	 * the grace window, commit what is available instead of waiting for the
	 * next utterance: at the end of a turn in silence that wait could last
	 * until the next speech or the max-line flush. */
	if (split <= 0) {
		if (grace_expired)
			w->have_boundary = 0;
		return;
	}
	if (split >= w->word_count && !grace_expired)
		return;
	if (split > w->word_count)
		split = w->word_count;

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
	w->transcribed++;
	if (w->srt && w->word_count > 0)
		pc_srt_add(w->srt, w->words[0].start, w->words[w->word_count - 1].end, line);
	w->word_count = 0;
	w->have_boundary = 0;
	w->partial[0] = '\0';
	publish(w);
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
	if (w->streaming) {
		set_status(w, "waiting for speech");
		PC_LOG_INFO("worker: streaming session opened (cache-aware EOU model)");
	} else {
		PC_LOG_INFO("worker: model is not cache-aware; segmented mode");
	}

	diar_open(w);
	identity_open(w);

	/* A streaming model gets attribution from the SAS stream, which replaces
	 * the EOU session because labels must advance with the words. A segmented
	 * model keeps its own segmentation and attributes each finished segment. */
	if (w->labels_enabled && w->diar && w->streaming) {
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
		notify_pane(w);
		return 0;
	}

	if (w->labels_enabled && w->diar) {
		pc_roll_init(&w->diar_ring, (size_t)DIA_CONTEXT_SECONDS * TARGET_RATE);
		w->diar_buf = malloc((size_t)DIA_CONTEXT_SECONDS * TARGET_RATE * sizeof(float));
	}

	max_out = (READ_CHUNK * TARGET_RATE) / (w->source_rate > 0 ? w->source_rate : 48000) + 64;
	w->in_buf = malloc(READ_CHUNK * sizeof(float));
	w->seg_cap = SEGMENT_MAX;
	w->segment = malloc(SEGMENT_MAX * sizeof(float));
	if (!w->in_buf || !w->segment) {
		set_status(w, "out of memory");
		notify_pane(w);
		return 0;
	}
	(void)max_out;

	if (w->sas_mode)
		snprintf(w->mode, sizeof(w->mode), "speaker-attributed streaming");
	else if (w->streaming)
		snprintf(w->mode, sizeof(w->mode), "streaming (EOU)");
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
		char err[256];

		if (pc_pk_stream_finalize(w->stream, w->json, sizeof(w->json), err, sizeof(err)) == 0) {
			parse_words(w, w->json);
			streaming_flush(w);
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
	set_status(w, "starting");

	InterlockedIncrement(&g_active_workers);
	w->thread = CreateThread(NULL, 0, worker_main, w, 0, NULL);
	if (!w->thread) {
		InterlockedDecrement(&g_active_workers);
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
		pc_bank_save(&w->bank, w->bank_path);
		w->speakers_seen = w->bank.count;
		rc = 0;
	}
	LeaveCriticalSection(&w->bank_lock);
	return rc;
}
