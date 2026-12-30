/*
 * parakeet-attrib.c - VAD, diarization and speaker-attributed streaming.
 *
 * Kept separate from parakeet-api.c because these are a different concern: they
 * load additional models (VAD, diarization) and expose their own handle types.
 * The ASR handle stays owned by parakeet-api.
 */

#include "parakeet-api.h"
#include "parakeet-attrib.h"

#include <windows.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef void *(*load_fn)(const char *);
typedef void *(*load_component_fn)(const char *, const char *);
typedef const char *(*load_error_fn)(void);
typedef const char *(*last_error_fn)(void *);
typedef void (*free_fn)(void *);
typedef void (*free_string_fn)(char *);

typedef void *(*vad_begin_fn)(void *, int, const char *);
typedef char *(*vad_feed_fn)(void *, const float *, int, int);
typedef void (*vad_free_fn)(void *);

typedef char *(*tnd_json_fn)(void *, void *, const float *, int, int);

typedef void *(*diar_stream_begin_fn)(void *, int);
typedef int (*diar_stream_feed_fn)(void *, const float *, int, int, void **, int *);
typedef int (*diar_stream_active_fn)(void *, void **, int *);
typedef void (*diar_stream_free_fn)(void *);
typedef void (*free_diar_segs_fn)(void *);
typedef float (*diar_stream_time_fn)(void *);

typedef struct parakeet_diar_segment {
	int speaker;
	float start;
	float end;
} parakeet_diar_segment;

typedef void *(*sas_begin_fn)(void *, void *, int);
typedef int (*sas_feed_fn)(void *, const float *, int, int, void **, int *);
typedef void (*sas_free_fn)(void *);
typedef void (*free_sas_fn)(void *, int);

typedef int (*speaker_embed_fn)(void *, const float *, int, int, float **, int *);
typedef void (*free_floats_fn)(float *);
typedef const char *(*speaker_string_fn)(const void *);

typedef struct parakeet_sas_result {
	int speaker;
	char *text;
	float start;
	float end;
	float conf;
} parakeet_sas_result;

struct pc_pk_vad {
	HMODULE lib;
	void *ctx;
	void *stream;
	last_error_fn last_error;
	free_fn free_ctx;
	free_string_fn free_string;
	vad_feed_fn feed;
	vad_free_fn stream_free;
};

struct pc_pk_diar {
	HMODULE lib;
	void *ctx;
	free_fn free_ctx;
	free_string_fn free_string;
	last_error_fn last_error;
};

struct pc_pk_speaker {
	HMODULE lib;
	void *ctx;
	free_fn free_ctx;
	last_error_fn last_error;
	speaker_embed_fn embed;
	free_floats_fn free_floats;
	speaker_string_fn family;
	speaker_string_fn identity;
};

struct pc_pk_sas {
	pc_parakeet *asr;
	pc_pk_diar *diar;
	void *stream;
	sas_feed_fn feed;
	sas_free_fn stream_free;
	free_sas_fn free_results;
};

struct pc_pk_diar_stream {
	pc_pk_diar *diar;
	void *stream;
	diar_stream_feed_fn feed;
	diar_stream_active_fn active;
	diar_stream_free_fn stream_free;
	free_diar_segs_fn free_segs;
	diar_stream_time_fn time;
};

static void set_err(char *err, size_t len, const char *fmt, ...)
{
	va_list args;

	if (!err || len == 0)
		return;
	va_start(args, fmt);
	vsnprintf(err, len, fmt, args);
	va_end(args);
}

static void add_library_dir(const char *library_path)
{
	wchar_t wide[MAX_PATH];
	wchar_t *slash;

	if (!library_path || !*library_path)
		return;
	if (MultiByteToWideChar(CP_UTF8, 0, library_path, -1, wide, MAX_PATH) == 0)
		return;

	for (wchar_t *p = wide; *p; ++p) {
		if (*p == L'/')
			*p = L'\\';
	}
	slash = wcsrchr(wide, L'\\');
	if (!slash)
		return;
	*slash = L'\0';
	AddDllDirectory(wide);
}

static HMODULE load_dll(const char *library_path)
{
	wchar_t wide[MAX_PATH];

	if (!library_path || !*library_path)
		return NULL;

	add_library_dir(library_path);
	if (MultiByteToWideChar(CP_UTF8, 0, library_path, -1, wide, MAX_PATH) == 0)
		return NULL;
	for (wchar_t *p = wide; *p; ++p) {
		if (*p == L'/')
			*p = L'\\';
	}
	return LoadLibraryExW(wide, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
}

static void append_escaped(char *dst, size_t dst_len, size_t *used, const char *src)
{
	while (src && *src) {
		char c = *src++;
		if ((c == '"' || c == '\\') && *used + 2 < dst_len) {
			dst[(*used)++] = '\\';
			dst[(*used)++] = c;
		} else if (*used + 1 < dst_len) {
			dst[(*used)++] = (c == '\n' || c == '\r') ? ' ' : c;
		}
	}
	dst[*used] = '\0';
}

/* ------------------------------------------------------------------------- */
/* VAD                                                                       */
/* ------------------------------------------------------------------------- */
pc_pk_vad *pc_pk_vad_open(const char *library_path, const char *model_path,
			  const char *component, char *err, size_t err_len)
{
	pc_pk_vad *v;
	load_fn load = NULL;
	load_component_fn load_component = NULL;
	load_error_fn load_error = NULL;
	vad_begin_fn begin = NULL;
	HMODULE lib;

	if (!library_path || !*library_path || !model_path || !*model_path) {
		set_err(err, err_len, "VAD needs a library and a model path");
		return NULL;
	}

	lib = load_dll(library_path);
	if (!lib) {
		set_err(err, err_len, "could not load '%s'", library_path);
		return NULL;
	}

	load = (load_fn)GetProcAddress(lib, "parakeet_capi_load");
	load_component = (load_component_fn)GetProcAddress(lib, "parakeet_capi_load_component");
	load_error = (load_error_fn)GetProcAddress(lib, "parakeet_capi_load_error");
	begin = (vad_begin_fn)GetProcAddress(lib, "parakeet_capi_vad_stream_begin");

	if (!load || !begin) {
		set_err(err, err_len, "'%s' has no VAD API", library_path);
		FreeLibrary(lib);
		return NULL;
	}

	v = calloc(1, sizeof(*v));
	if (!v) {
		FreeLibrary(lib);
		return NULL;
	}

	v->lib = lib;
	v->last_error = (last_error_fn)GetProcAddress(lib, "parakeet_capi_last_error");
	v->free_ctx = (free_fn)GetProcAddress(lib, "parakeet_capi_free");
	v->free_string = (free_string_fn)GetProcAddress(lib, "parakeet_capi_free_string");
	v->feed = (vad_feed_fn)GetProcAddress(lib, "parakeet_capi_vad_stream_feed_json");
	v->stream_free = (vad_free_fn)GetProcAddress(lib, "parakeet_capi_vad_stream_free");

	if (component && *component && load_component) {
		v->ctx = load_component(model_path, component);
	} else if (load_component) {
		/* An explicit path may point at a bundle; prefer its vad component
		 * and fall back to loading the file directly (standalone VAD model). */
		v->ctx = load_component(model_path, "vad");
		if (!v->ctx)
			v->ctx = load(model_path);
	} else {
		v->ctx = load(model_path);
	}

	if (!v->ctx) {
		const char *reason = load_error ? load_error() : NULL;
		set_err(err, err_len, "could not load VAD model: %s",
			(reason && *reason) ? reason : "unknown");
		FreeLibrary(lib);
		free(v);
		return NULL;
	}

	v->stream = begin(v->ctx, 16000, NULL);
	if (!v->stream) {
		const char *reason = v->last_error ? v->last_error(v->ctx) : NULL;
		set_err(err, err_len, "could not start the VAD stream: %s",
			(reason && *reason) ? reason : "unknown");
		if (v->free_ctx)
			v->free_ctx(v->ctx);
		FreeLibrary(lib);
		free(v);
		return NULL;
	}
	return v;
}

int pc_pk_vad_feed(pc_pk_vad *v, const float *pcm, size_t frames, char *out, size_t out_len,
		   char *err, size_t err_len)
{
	char *json;

	if (!v || !v->stream || !v->feed) {
		set_err(err, err_len, "no VAD stream");
		return -1;
	}

	json = v->feed(v->stream, pcm, (int)frames, 0);
	if (!json) {
		const char *reason = v->last_error ? v->last_error(v->ctx) : NULL;
		set_err(err, err_len, "VAD feed failed: %s", (reason && *reason) ? reason : "unknown");
		return -1;
	}

	snprintf(out, out_len, "%s", json);
	if (v->free_string)
		v->free_string(json);
	return 0;
}

void pc_pk_vad_close(pc_pk_vad *v)
{
	if (!v)
		return;
	if (v->stream && v->stream_free)
		v->stream_free(v->stream);
	if (v->ctx && v->free_ctx)
		v->free_ctx(v->ctx);
	if (v->lib)
		FreeLibrary(v->lib);
	free(v);
}

/* ------------------------------------------------------------------------- */
/* Diarization                                                               */
/* ------------------------------------------------------------------------- */
pc_pk_diar *pc_pk_diar_open(const char *library_path, const char *model_path,
			    const char *component, char *err, size_t err_len)
{
	pc_pk_diar *d;
	load_fn load = NULL;
	load_component_fn load_component = NULL;
	load_error_fn load_error = NULL;
	HMODULE lib;

	if (!library_path || !*library_path || !model_path || !*model_path) {
		set_err(err, err_len, "diarization needs a library and a model path");
		return NULL;
	}

	lib = load_dll(library_path);
	if (!lib) {
		set_err(err, err_len, "could not load '%s'", library_path);
		return NULL;
	}

	load = (load_fn)GetProcAddress(lib, "parakeet_capi_load");
	load_component = (load_component_fn)GetProcAddress(lib, "parakeet_capi_load_component");
	load_error = (load_error_fn)GetProcAddress(lib, "parakeet_capi_load_error");
	if (!load) {
		set_err(err, err_len, "'%s' has no loader", library_path);
		FreeLibrary(lib);
		return NULL;
	}

	d = calloc(1, sizeof(*d));
	if (!d) {
		FreeLibrary(lib);
		return NULL;
	}

	d->lib = lib;
	d->free_ctx = (free_fn)GetProcAddress(lib, "parakeet_capi_free");
	d->free_string = (free_string_fn)GetProcAddress(lib, "parakeet_capi_free_string");
	d->last_error = (last_error_fn)GetProcAddress(lib, "parakeet_capi_last_error");

	if (component && *component && load_component) {
		d->ctx = load_component(model_path, component);
	} else if (load_component) {
		/* Same for diarization: a bundle path should select its diar
		 * component, while a standalone diarization file loads directly. */
		d->ctx = load_component(model_path, "diar");
		if (!d->ctx)
			d->ctx = load(model_path);
	} else {
		d->ctx = load(model_path);
	}

	if (!d->ctx) {
		const char *reason = load_error ? load_error() : NULL;
		set_err(err, err_len, "could not load diarization model: %s",
			(reason && *reason) ? reason : "unknown");
		FreeLibrary(lib);
		free(d);
		return NULL;
	}
	return d;
}

void pc_pk_diar_close(pc_pk_diar *d)
{
	if (!d)
		return;
	if (d->ctx && d->free_ctx)
		d->free_ctx(d->ctx);
	if (d->lib)
		FreeLibrary(d->lib);
	free(d);
}

static int copy_diar_segments(parakeet_diar_segment *segs, int n, pc_diar_segment *out,
			      int max_segments, int *count)
{
	int copy = n;

	if (!count)
		return -1;
	*count = 0;
	if (!segs || n <= 0)
		return 0;
	if (copy > max_segments)
		copy = max_segments;
	for (int i = 0; i < copy; ++i) {
		out[i].speaker = segs[i].speaker;
		out[i].start = (double)segs[i].start;
		out[i].end = (double)segs[i].end;
	}
	*count = copy;
	return 0;
}

pc_pk_diar_stream *pc_pk_diar_stream_open(pc_pk_diar *diar, int latency, char *err,
					  size_t err_len)
{
	diar_stream_begin_fn begin;
	pc_pk_diar_stream *s;

	if (!diar || !diar->ctx || !diar->lib) {
		set_err(err, err_len, "diarization model is not loaded");
		return NULL;
	}
	begin = (diar_stream_begin_fn)GetProcAddress(
		diar->lib, "parakeet_capi_diarize_stream_begin_latency");
	if (!begin) {
		set_err(err, err_len, "runtime has no streaming diarization API");
		return NULL;
	}
	s = calloc(1, sizeof(*s));
	if (!s) {
		set_err(err, err_len, "out of memory");
		return NULL;
	}
	s->diar = diar;
	s->feed = (diar_stream_feed_fn)GetProcAddress(
		diar->lib, "parakeet_capi_diarize_stream_feed");
	s->active = (diar_stream_active_fn)GetProcAddress(
		diar->lib, "parakeet_capi_diarize_stream_active");
	s->stream_free = (diar_stream_free_fn)GetProcAddress(
		diar->lib, "parakeet_capi_diarize_stream_free");
	s->free_segs = (free_diar_segs_fn)GetProcAddress(
		diar->lib, "parakeet_capi_free_diar_segments");
	s->time = (diar_stream_time_fn)GetProcAddress(
		diar->lib, "parakeet_capi_diarize_stream_time");
	if (!s->feed || !s->active || !s->stream_free || !s->free_segs) {
		set_err(err, err_len, "runtime is missing streaming diarization entry points");
		free(s);
		return NULL;
	}
	s->stream = begin(diar->ctx, latency);
	if (!s->stream) {
		const char *reason = diar->last_error ? diar->last_error(diar->ctx) : NULL;
		set_err(err, err_len, "could not start streaming diarization: %s",
			(reason && *reason) ? reason : "unknown error");
		free(s);
		return NULL;
	}
	return s;
}

void pc_pk_diar_stream_close(pc_pk_diar_stream *s)
{
	if (!s)
		return;
	if (s->stream && s->stream_free)
		s->stream_free(s->stream);
	free(s);
}

int pc_pk_diar_stream_feed(pc_pk_diar_stream *s, const float *pcm, size_t frames, int is_last,
			   pc_diar_segment *out, int max_segments, int *count, char *err,
			   size_t err_len)
{
	parakeet_diar_segment *segs = NULL;
	int n = 0, rc;

	if (count)
		*count = 0;
	if (!s || !s->stream || !s->feed || !out || !count || max_segments <= 0) {
		set_err(err, err_len, "invalid streaming diarization request");
		return -1;
	}
	rc = s->feed(s->stream, pcm, (int)frames, is_last, (void **)&segs, &n);
	if (rc != 0) {
		const char *reason = s->diar && s->diar->last_error
				     ? s->diar->last_error(s->diar->ctx)
				     : NULL;
		set_err(err, err_len, "streaming diarization feed failed: %s",
			(reason && *reason) ? reason : "unknown error");
		if (segs && s->free_segs)
			s->free_segs(segs);
		return -1;
	}
	rc = copy_diar_segments(segs, n, out, max_segments, count);
	if (segs && s->free_segs)
		s->free_segs(segs);
	return rc;
}

int pc_pk_diar_stream_active(pc_pk_diar_stream *s, pc_diar_segment *out, int max_segments,
			     int *count, char *err, size_t err_len)
{
	parakeet_diar_segment *segs = NULL;
	int n = 0, rc;

	if (count)
		*count = 0;
	if (!s || !s->stream || !s->active || !out || !count || max_segments <= 0) {
		set_err(err, err_len, "invalid streaming diarization request");
		return -1;
	}
	rc = s->active(s->stream, (void **)&segs, &n);
	if (rc != 0) {
		set_err(err, err_len, "streaming diarization active query failed");
		if (segs && s->free_segs)
			s->free_segs(segs);
		return -1;
	}
	rc = copy_diar_segments(segs, n, out, max_segments, count);
	if (segs && s->free_segs)
		s->free_segs(segs);
	return rc;
}

float pc_pk_diar_stream_time(pc_pk_diar_stream *s)
{
	return (s && s->stream && s->time) ? s->time(s->stream) : 0.0f;
}

int pc_pk_transcribe_diarized_json(pc_parakeet *asr, pc_pk_diar *diar, const float *pcm,
				   size_t frames, int sample_rate, char *out, size_t out_len,
				   char *err, size_t err_len)
{
	tnd_json_fn fn;
	char *json;
	void *asr_ctx;

	if (!asr || !diar || !diar->ctx) {
		set_err(err, err_len, "diarized transcription needs both models");
		return -1;
	}

	asr_ctx = pc_pk_ctx(asr);
	if (!asr_ctx) {
		set_err(err, err_len, "no ASR context");
		return -1;
	}

	fn = (tnd_json_fn)GetProcAddress(diar->lib, "parakeet_capi_transcribe_and_diarize_json");
	if (!fn) {
		set_err(err, err_len, "'parakeet.dll' has no diarized transcription API");
		return -1;
	}

	json = fn(asr_ctx, diar->ctx, pcm, (int)frames, sample_rate);
	if (!json) {
		const char *reason = diar->last_error ? diar->last_error(diar->ctx) : NULL;
		set_err(err, err_len, "diarized transcription failed: %s",
			(reason && *reason) ? reason : "unknown");
		return -1;
	}

	snprintf(out, out_len, "%s", json);
	if (diar->free_string)
		diar->free_string(json);
	return 0;
}

/* ------------------------------------------------------------------------- */
/* Speaker-attributed streaming ASR                                          */
/* ------------------------------------------------------------------------- */
pc_pk_sas *pc_pk_sas_open(pc_parakeet *asr, pc_pk_diar *diar, int latency, char *err,
			  size_t err_len)
{
	pc_pk_sas *s;
	sas_begin_fn begin;
	void *asr_ctx;

	if (!asr || !diar || !diar->ctx) {
		set_err(err, err_len, "speaker attribution needs ASR and diarization models");
		return NULL;
	}

	asr_ctx = pc_pk_ctx(asr);
	if (!asr_ctx) {
		set_err(err, err_len, "no ASR context");
		return NULL;
	}

	begin = (sas_begin_fn)GetProcAddress(diar->lib,
					     "parakeet_capi_sas_stream_begin_latency");
	if (!begin) {
		set_err(err, err_len, "'parakeet.dll' has no speaker-attributed streaming API");
		return NULL;
	}

	s = calloc(1, sizeof(*s));
	if (!s)
		return NULL;

	s->asr = asr;
	s->diar = diar;
	s->feed = (sas_feed_fn)GetProcAddress(diar->lib, "parakeet_capi_sas_stream_feed");
	s->stream_free = (sas_free_fn)GetProcAddress(diar->lib, "parakeet_capi_sas_stream_free");
	s->free_results = (free_sas_fn)GetProcAddress(diar->lib, "parakeet_capi_free_sas_results");

	s->stream = begin(asr_ctx, diar->ctx, latency);
	if (!s->stream) {
		const char *reason = diar->last_error ? diar->last_error(diar->ctx) : NULL;
		set_err(err, err_len, "could not start speaker-attributed streaming: %s",
			(reason && *reason) ? reason : "unknown");
		free(s);
		return NULL;
	}
	return s;
}

int pc_pk_sas_feed(pc_pk_sas *s, const float *pcm, size_t frames, int is_last, char *out,
		   size_t out_len, char *err, size_t err_len)
{
	parakeet_sas_result *results = NULL;
	int count = 0, rc, i;
	size_t used;

	if (!s || !s->stream || !s->feed) {
		set_err(err, err_len, "no speaker-attributed stream");
		return -1;
	}

	rc = s->feed(s->stream, pcm, (int)frames, is_last, (void **)&results, &count);
	if (rc != 0) {
		set_err(err, err_len, "speaker-attributed feed failed");
		return -1;
	}

	snprintf(out, out_len, "{\"utterances\":[");
	used = strlen(out);
	for (i = 0; i < count; ++i) {
		int n = snprintf(out + used, out_len - used,
				 "%s{\"speaker\":%d,\"text\":\"", i ? "," : "",
				 results[i].speaker);
		if (n < 0 || (size_t)n >= out_len - used)
			break;
		used += (size_t)n;
		append_escaped(out, out_len, &used, results[i].text ? results[i].text : "");
		n = snprintf(out + used, out_len - used, "\",\"start\":%.3f,\"end\":%.3f}",
			     results[i].start, results[i].end);
		if (n < 0 || (size_t)n >= out_len - used)
			break;
		used += (size_t)n;
	}
	snprintf(out + used, out_len - used, "]}");

	if (results && s->free_results)
		s->free_results(results, count);
	return 0;
}

void pc_pk_sas_close(pc_pk_sas *s)
{
	if (!s)
		return;
	if (s->stream && s->stream_free)
		s->stream_free(s->stream);
	free(s);
}

/* --- speaker encoder --------------------------------------------------- */

pc_pk_speaker *pc_pk_speaker_open(const char *library_path, const char *model_path,
				  const char *component, char *err, size_t err_len)
{
	pc_pk_speaker *s;
	load_fn load = NULL;
	load_component_fn load_component = NULL;
	load_error_fn load_error = NULL;
	HMODULE lib;

	if (!library_path || !*library_path || !model_path || !*model_path) {
		set_err(err, err_len, "speaker encoder needs a library and a model path");
		return NULL;
	}

	lib = load_dll(library_path);
	if (!lib) {
		set_err(err, err_len, "could not load '%s'", library_path);
		return NULL;
	}

	load = (load_fn)GetProcAddress(lib, "parakeet_capi_load");
	load_component = (load_component_fn)GetProcAddress(lib, "parakeet_capi_load_component");
	load_error = (load_error_fn)GetProcAddress(lib, "parakeet_capi_load_error");
	if (!load) {
		set_err(err, err_len, "'%s' has no loader", library_path);
		FreeLibrary(lib);
		return NULL;
	}

	s = calloc(1, sizeof(*s));
	if (!s) {
		FreeLibrary(lib);
		return NULL;
	}

	s->lib = lib;
	s->free_ctx = (free_fn)GetProcAddress(lib, "parakeet_capi_free");
	s->last_error = (last_error_fn)GetProcAddress(lib, "parakeet_capi_last_error");
	s->embed = (speaker_embed_fn)GetProcAddress(lib, "parakeet_capi_speaker_embed_pcm");
	s->free_floats = (free_floats_fn)GetProcAddress(lib, "parakeet_capi_free_floats");
	s->family = (speaker_string_fn)GetProcAddress(lib, "parakeet_capi_speaker_encoder_family");
	s->identity = (speaker_string_fn)GetProcAddress(lib, "parakeet_capi_speaker_identity");

	if (!s->embed) {
		set_err(err, err_len, "'%s' has no speaker embedding API (needs ABI v10+)",
			library_path);
		FreeLibrary(lib);
		free(s);
		return NULL;
	}

	if (component && *component && load_component) {
		s->ctx = load_component(model_path, component);
	} else if (load_component) {
		/* An explicit path may still be a bundle: prefer its voice component
		 * and fall back to loading the file directly (standalone encoder). */
		s->ctx = load_component(model_path, "voice");
		if (!s->ctx)
			s->ctx = load(model_path);
	} else {
		s->ctx = load(model_path);
	}

	if (!s->ctx) {
		const char *reason = load_error ? load_error() : NULL;
		set_err(err, err_len, "could not load speaker encoder: %s",
			(reason && *reason) ? reason : "unknown");
		FreeLibrary(lib);
		free(s);
		return NULL;
	}
	return s;
}

void pc_pk_speaker_close(pc_pk_speaker *s)
{
	if (!s)
		return;
	if (s->ctx && s->free_ctx)
		s->free_ctx(s->ctx);
	if (s->lib)
		FreeLibrary(s->lib);
	free(s);
}

int pc_pk_speaker_embed(pc_pk_speaker *s, const float *pcm, size_t frames, float *out,
			int out_cap, char *err, size_t err_len)
{
	float *embedding = NULL;
	int dim = 0;
	int copy;

	if (!s || !s->ctx || !s->embed || !out || out_cap <= 0) {
		set_err(err, err_len, "invalid speaker embedding request");
		return -1;
	}
	if (frames == 0) {
		set_err(err, err_len, "no audio to embed");
		return -1;
	}

	if (s->embed(s->ctx, pcm, (int)frames, 16000, &embedding, &dim) != 0 || !embedding) {
		const char *reason = s->last_error ? s->last_error(s->ctx) : NULL;
		set_err(err, err_len, "speaker embedding failed: %s",
			(reason && *reason) ? reason : "unknown");
		return -1;
	}

	copy = dim < out_cap ? dim : out_cap;
	memcpy(out, embedding, (size_t)copy * sizeof(float));
	if (s->free_floats)
		s->free_floats(embedding);

	return copy;
}

const char *pc_pk_speaker_family(const pc_pk_speaker *s)
{
	const char *value = s && s->family && s->ctx ? s->family(s->ctx) : NULL;

	return value ? value : "";
}

const char *pc_pk_speaker_identity(const pc_pk_speaker *s)
{
	const char *value = s && s->identity && s->ctx ? s->identity(s->ctx) : NULL;

	return value ? value : "";
}
