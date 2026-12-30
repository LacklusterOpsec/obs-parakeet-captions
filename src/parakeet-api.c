#include "parakeet-api.h"

#include <windows.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "parakeet-common.h"

typedef void *(*load_fn)(const char *);
typedef void *(*load_component_fn)(const char *, const char *);
typedef const char *(*load_error_fn)(void);
typedef const char *(*last_error_fn)(void *);
typedef void (*free_fn)(void *);
typedef char *(*transcribe_lang_fn)(void *, const float *, int, int, int, const char *);
typedef void (*free_string_fn)(char *);
typedef int (*abi_fn)(void);
typedef void *(*stream_begin_fn)(void *, const char *);
typedef char *(*stream_feed_fn)(void *, const float *, int);
typedef char *(*stream_finalize_fn)(void *);
typedef void (*stream_free_fn)(void *);
typedef int (*stream_reset_fn)(void *);
typedef int (*stream_caps_fn)(const void *);
typedef int (*set_device_fn)(const char *);
typedef const char *(*device_error_fn)(void);
typedef const char *(*active_device_fn)(void);
typedef int (*device_count_fn)(void);
typedef const char *(*device_index_str_fn)(int);

struct pc_parakeet {
	HMODULE lib;
	void *ctx;
	int abi;
	char active_device[48];
	last_error_fn last_error;
	free_fn free_ctx;
	transcribe_lang_fn transcribe_lang;
	free_string_fn free_string;
	stream_begin_fn stream_begin;
	stream_feed_fn stream_feed;
	stream_finalize_fn stream_finalize;
	stream_free_fn stream_free;
	stream_reset_fn stream_reset;
	stream_caps_fn stream_caps;
};

struct pc_pk_stream {
	pc_parakeet *pk;
	void *stream;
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

static void *lookup(HMODULE lib, const char *name)
{
	void *fn = (void *)GetProcAddress(lib, name);
	return fn;
}

static void normalize_slashes(wchar_t *wide)
{
	for (; *wide; ++wide) {
		if (*wide == L'/')
			*wide = L'\\';
	}
}

static void add_library_dir(const char *library_path)
{
	wchar_t wide[MAX_PATH];
	wchar_t *slash;
	DWORD len;

	if (!library_path || !*library_path)
		return;

	len = MultiByteToWideChar(CP_UTF8, 0, library_path, -1, wide, MAX_PATH);
	if (len == 0)
		return;

	normalize_slashes(wide);

	slash = wcsrchr(wide, L'\\');
	if (!slash)
		return;
	*slash = L'\0';

	AddDllDirectory(wide);
}

static pc_parakeet *open_impl(const char *library_path, const char *model_path,
			      const char *component, const char *device, int allow_reset,
			      char *err, size_t err_len)
{
	pc_parakeet *pk;
	load_fn load;
	load_component_fn load_component;
	load_error_fn load_error;
	abi_fn abi_version;
	wchar_t wide[MAX_PATH];

	if (!library_path || !*library_path || !model_path || !*model_path) {
		set_err(err, err_len, "model and library paths are required");
		return NULL;
	}

	pk = calloc(1, sizeof(*pk));
	if (!pk) {
		set_err(err, err_len, "out of memory");
		return NULL;
	}

	add_library_dir(library_path);
	if (MultiByteToWideChar(CP_UTF8, 0, library_path, -1, wide, MAX_PATH) == 0) {
		set_err(err, err_len, "invalid library path");
		free(pk);
		return NULL;
	}
	normalize_slashes(wide);

	/* LOAD_WITH_ALTERED_SEARCH_PATH resolves the DLL's own neighbours
	 * (pkc_ggml*.dll, CUDA runtime when used) before the normal search order.
	 * It cannot be combined with the LOAD_LIBRARY_SEARCH_* flags. */
	pk->lib = LoadLibraryExW(wide, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
	if (!pk->lib) {
		DWORD last = GetLastError();
		HMODULE clash = GetModuleHandleW(L"ggml.dll");

		if (last == 127 && clash) {
			set_err(err, err_len,
				"could not load '%s' (error 127): 'ggml.dll' is already loaded "
				"in this OBS process by another plugin (obs-localvocal ships "
				"one). Disable/remove obs-localvocal, or build parakeet "
				"statically into this plugin.",
				library_path);
		} else if (last == 126) {
			set_err(err, err_len,
				"could not load '%s' (error 126): a dependency is missing. "
				"Check `dumpbin /dependents` on parakeet.dll and its pkc_ggml* "
				"neighbours; the CUDA runtime and vcomp140 must sit beside them "
				"for CUDA variants, and the Vulkan variant needs the system "
				"Vulkan loader (vulkan-1.dll).",
				library_path);
		} else {
			set_err(err, err_len, "could not load '%s' (error %lu)", library_path, last);
		}
		free(pk);
		return NULL;
	}

	/* Select the device before any model/context exists. The runtime API
	 * resets its process-global backend; the caller only passes
	 * allow_reset=1 when no other worker/model from this runtime is alive. */
	if (allow_reset) {
		set_device_fn set_device = (set_device_fn)lookup(pk->lib,
								 "parakeet_capi_set_device");
		const char *want = device ? device : "";
		if (set_device) {
			if (!set_device(want)) {
				device_error_fn dev_err =
					(device_error_fn)lookup(pk->lib,
								"parakeet_capi_device_error");
				const char *reason = dev_err ? dev_err() : NULL;
				set_err(err, err_len, "could not select device '%s': %s", want,
					(reason && *reason) ? reason : "unknown error");
				FreeLibrary(pk->lib);
				free(pk);
				return NULL;
			}
		} else {
			/* Runtime predating the device API: works only before its
			 * backend is first created. */
			_putenv_s("PARAKEET_DEVICE", want);
		}
	}
	/* If allow_reset is 0, another worker is using the runtime; leave the
	 * current device alone. Restarting OBS applies the saved setting later. */

	load = (load_fn)lookup(pk->lib, "parakeet_capi_load");
	load_component = (load_component_fn)lookup(pk->lib, "parakeet_capi_load_component");
	load_error = (load_error_fn)lookup(pk->lib, "parakeet_capi_load_error");
	abi_version = (abi_fn)lookup(pk->lib, "parakeet_capi_abi_version");
	pk->last_error = (last_error_fn)lookup(pk->lib, "parakeet_capi_last_error");
	pk->free_ctx = (free_fn)lookup(pk->lib, "parakeet_capi_free");
	pk->free_string = (free_string_fn)lookup(pk->lib, "parakeet_capi_free_string");
	pk->transcribe_lang = (transcribe_lang_fn)lookup(pk->lib, "parakeet_capi_transcribe_pcm_lang");
	pk->stream_begin = (stream_begin_fn)lookup(pk->lib, "parakeet_capi_stream_begin_lang");
	pk->stream_feed = (stream_feed_fn)lookup(pk->lib, "parakeet_capi_stream_feed_json");
	pk->stream_finalize = (stream_finalize_fn)lookup(pk->lib, "parakeet_capi_stream_finalize_json");
	pk->stream_free = (stream_free_fn)lookup(pk->lib, "parakeet_capi_stream_free");
	pk->stream_reset = (stream_reset_fn)lookup(pk->lib, "parakeet_capi_stream_reset");
	pk->stream_caps = (stream_caps_fn)lookup(pk->lib, "parakeet_capi_stream_caps");

	if (!load || !load_error || !abi_version || !pk->last_error || !pk->free_ctx ||
	    !pk->free_string || !pk->transcribe_lang) {
		set_err(err, err_len, "'%s' does not export the parakeet C API (ABI 10+)",
			library_path);
		FreeLibrary(pk->lib);
		free(pk);
		return NULL;
	}

	pk->abi = abi_version();

	if (component && *component && load_component)
		pk->ctx = load_component(model_path, component);
	else
		pk->ctx = load(model_path);

	if (!pk->ctx) {
		const char *reason = load_error ? load_error() : NULL;
		set_err(err, err_len, "could not load model: %s", (reason && *reason) ? reason : "unknown");
		FreeLibrary(pk->lib);
		free(pk);
		return NULL;
	}

	{
		active_device_fn active = (active_device_fn)lookup(pk->lib,
								   "parakeet_capi_active_device");
		if (active) {
			const char *name = active();
			snprintf(pk->active_device, sizeof(pk->active_device), "%s",
				 name ? name : "");
		}
	}
	return pk;
}

pc_parakeet *pc_pk_open(const char *library_path, const char *model_path, const char *component,
			char *err, size_t err_len)
{
	return open_impl(library_path, model_path, component, NULL, 0, err, err_len);
}

pc_parakeet *pc_pk_open_device(const char *library_path, const char *model_path,
			       const char *component, const char *device, int allow_reset,
			       char *err, size_t err_len)
{
	return open_impl(library_path, model_path, component, device, allow_reset, err, err_len);
}

const char *pc_pk_active_device(const pc_parakeet *pk)
{
	return (pk && pk->active_device[0]) ? pk->active_device : "?";
}

int pc_pk_devices(const char *library_path, pc_pk_device *out, int max_devices)
{
	wchar_t wide[MAX_PATH];
	HMODULE lib;
	device_count_fn count_devices;
	device_index_str_fn device_name;
	device_index_str_fn device_description;
	device_index_str_fn device_type;
	int count, n, i;

	if (!library_path || !*library_path || !out || max_devices <= 0)
		return 0;

	add_library_dir(library_path);
	if (MultiByteToWideChar(CP_UTF8, 0, library_path, -1, wide, MAX_PATH) == 0)
		return 0;
	normalize_slashes(wide);
	lib = LoadLibraryExW(wide, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
	if (!lib)
		return 0;

	count_devices = (device_count_fn)lookup(lib, "parakeet_capi_device_count");
	device_name = (device_index_str_fn)lookup(lib, "parakeet_capi_device_name");
	device_description =
		(device_index_str_fn)lookup(lib, "parakeet_capi_device_description");
	device_type = (device_index_str_fn)lookup(lib, "parakeet_capi_device_type");
	if (!count_devices || !device_name || !device_description || !device_type) {
		FreeLibrary(lib);
		return 0;
	}

	count = count_devices();
	n = 0;
	for (i = 0; i < count && n < max_devices; ++i) {
		const char *name = device_name(i);
		const char *desc = device_description(i);
		const char *type = device_type(i);
		if (!name || !*name)
			continue;
		snprintf(out[n].name, sizeof(out[n].name), "%s", name);
		snprintf(out[n].description, sizeof(out[n].description), "%s", desc ? desc : "");
		snprintf(out[n].type, sizeof(out[n].type), "%s", type ? type : "");
		++n;
	}
	FreeLibrary(lib);
	return n;
}

void pc_pk_close(pc_parakeet *pk)
{
	if (!pk)
		return;
	if (pk->ctx && pk->free_ctx)
		pk->free_ctx(pk->ctx);
	if (pk->lib)
		FreeLibrary(pk->lib);
	free(pk);
}

int pc_pk_abi(const pc_parakeet *pk)
{
	return pk ? pk->abi : 0;
}

void *pc_pk_ctx(pc_parakeet *pk)
{
	return pk ? pk->ctx : NULL;
}

int pc_pk_transcribe(pc_parakeet *pk, const float *pcm, size_t frames, int sample_rate,
		     const char *language, char *out, size_t out_len, char *err, size_t err_len)
{
	char *text;
	const char *reason;

	if (!pk || !pk->ctx || !pcm || frames == 0) {
		set_err(err, err_len, "no model loaded");
		return -1;
	}

	text = pk->transcribe_lang(pk->ctx, pcm, (int)frames, sample_rate, 0, language ? language : "");
	if (!text) {
		reason = pk->last_error(pk->ctx);
		set_err(err, err_len, "transcription failed: %s", (reason && *reason) ? reason : "unknown");
		return -1;
	}

	snprintf(out, out_len, "%s", text);
	pk->free_string(text);
	return 0;
}

static int copy_json(pc_parakeet *pk, char *json, char *out, size_t out_len, char *err,
		     size_t err_len)
{
	const char *reason;

	if (!json) {
		reason = pk->last_error ? pk->last_error(pk->ctx) : NULL;
		set_err(err, err_len, "streaming call failed: %s",
			(reason && *reason) ? reason : "unknown");
		return -1;
	}

	snprintf(out, out_len, "%s", json);
	pk->free_string(json);
	return 0;
}

int pc_pk_stream_caps(const pc_parakeet *pk)
{
	if (!pk || !pk->ctx || !pk->stream_caps)
		return 0;
	return pk->stream_caps(pk->ctx);
}

int pc_pk_stream_reset(pc_pk_stream *s)
{
	if (!s || !s->stream || !s->pk || !s->pk->stream_reset)
		return -1;
	return s->pk->stream_reset(s->stream);
}

pc_pk_stream *pc_pk_stream_open(pc_parakeet *pk, const char *language)
{
	pc_pk_stream *s;

	if (!pk || !pk->ctx || !pk->stream_begin || !pk->stream_feed || !pk->stream_free)
		return NULL;

	s = calloc(1, sizeof(*s));
	if (!s)
		return NULL;

	s->pk = pk;
	s->stream = pk->stream_begin(pk->ctx, language ? language : "");
	if (!s->stream) {
		free(s);
		return NULL;
	}
	return s;
}

int pc_pk_stream_feed(pc_pk_stream *s, const float *pcm, size_t frames, char *out, size_t out_len,
		      char *err, size_t err_len)
{
	if (!s || !s->stream) {
		set_err(err, err_len, "no streaming session");
		return -1;
	}
	return copy_json(s->pk, s->pk->stream_feed(s->stream, pcm, (int)frames), out, out_len, err,
			 err_len);
}

int pc_pk_stream_finalize(pc_pk_stream *s, char *out, size_t out_len, char *err, size_t err_len)
{
	if (!s || !s->stream) {
		set_err(err, err_len, "no streaming session");
		return -1;
	}
	return copy_json(s->pk, s->pk->stream_finalize(s->stream), out, out_len, err, err_len);
}

void pc_pk_stream_close(pc_pk_stream *s)
{
	if (!s)
		return;
	if (s->stream && s->pk->stream_free)
		s->pk->stream_free(s->stream);
	free(s);
}
