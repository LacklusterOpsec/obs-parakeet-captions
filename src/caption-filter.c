/*
 * parakeet_captions_filter - audio tap on any OBS source.
 *
 * The filter owns its per-instance state, passes audio through untouched, and
 * keeps a standard OBS text source in sync with the caption set. Speech capture
 * and transcription attach to filter_audio() later (tasks group 3/4).
 */

#include <windows.h>

#include <obs-module.h>
#include <media-io/audio-io.h>
#include <plugin-support.h>

#include <stdlib.h>
#include <string.h>

#include "parakeet-common.h"
#include "parakeet-api.h"
#include "caption-text.h"
#include "caption-worker.h"
#include "audio-ring.h"
#include "audio-tap.h"
#include "model-manager.h"
#include "model-store.h"
#include "speaker-bank.h"
#include "status-text.h"
#include "manager-dialog.h"

#define DEFAULT_TEXT_SOURCE "Parakeet Captions"
#define TAP_CAPACITY_FRAMES (48000 * 4) /* 4 s at 48 kHz */
#define TAP_SCRATCH_FRAMES 8192

struct caption_filter {
	obs_source_t *source;
	obs_data_t *settings; /* live settings, for the model buttons */
	char id[64];          /* stable across restarts, saved in settings */
	char *source_name;    /* the OBS source this filter sits on */
	char text_name[160];  /* text source captions are written to */
	obs_source_t *text_source;
	bool active;
	uint64_t callbacks;   /* audio callbacks seen */
	uint64_t frames_seen; /* audio frames seen */
	pc_ring *ring;        /* audio handoff to the transcription worker */
	HANDLE wake_event;    /* auto-reset event signalled by the audio callback */
	float *scratch;       /* preallocated downmix buffer (audio thread) */
	pc_worker *worker;    /* null until activate */
	char model_path[512];
	char library_path[512];
	char device[48];
	char srt_path[512];
	char component[64];
	char vad_path[512];
	char diar_path[512];
	char speaker_path[512];
	float speaker_threshold;
	int labels_enabled;
	int diar_latency;
	char default_lib[600];
	double srt_offset_s;
	char language[64];
	int caption_lines;
	int max_segment_seconds;
	int sample_rate;      /* OBS mix rate, what the ring holds */
};

static const char *filter_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return obs_module_text("FilterName");
}

static void filter_resolve_text(struct caption_filter *f);

static void filter_defaults(obs_data_t *settings)
{
	obs_data_set_default_string(settings, "caption_text_source", DEFAULT_TEXT_SOURCE);
	obs_data_set_default_string(settings, "model_path", "");
	obs_data_set_default_string(settings, "library_path", "");
	obs_data_set_default_string(settings, "device", "");
	obs_data_set_default_string(settings, "language", "en");
	obs_data_set_default_int(settings, "caption_lines", 3);
	obs_data_set_default_int(settings, "max_segment_seconds", 3);
	obs_data_set_default_string(settings, "srt_path", "");
	obs_data_set_default_string(settings, "model_component", "");
	obs_data_set_default_string(settings, "model_download", "");
	obs_data_set_default_string(settings, "vad_path", "");
	obs_data_set_default_string(settings, "diar_path", "");
	obs_data_set_default_string(settings, "speaker_path", "");
	obs_data_set_default_double(settings, "speaker_threshold", 0.45);
	obs_data_set_default_bool(settings, "labels_enabled", false);
	obs_data_set_default_int(settings, "diar_latency", 2); /* very low */
	obs_data_set_default_double(settings, "srt_offset_s", 0.0);
}

static void filter_stop_worker(struct caption_filter *f)
{
	if (f->worker) {
		pc_worker_stop(f->worker);
		f->worker = NULL;
	}
}

static const char *filter_resolve_library(struct caption_filter *f)
{
	if (!f)
		return "";
	if (f->library_path[0])
		return f->library_path;

	/* No explicit library: use the runtime shipped with the plugin. */
	f->default_lib[0] = '\0';
	{
		const char *data = obs_get_module_data_path(obs_current_module());
		if (data && *data) {
			snprintf(f->default_lib, sizeof(f->default_lib), "%s/bin/parakeet.dll", data);

			/* OBS returns a path relative to its bin directory; LoadLibraryEx
			 * with LOAD_WITH_ALTERED_SEARCH_PATH requires an absolute one. */
			{
				char absolute[1024];
				if (_fullpath(absolute, f->default_lib, sizeof(absolute)))
					snprintf(f->default_lib, sizeof(f->default_lib), "%s", absolute);
			}
		}
	}
	return f->default_lib;
}

static void filter_notify_properties(void *user)
{
	const struct caption_filter *f = user;

	if (f && f->source)
		obs_source_update_properties(f->source);
}

static void filter_start_worker(struct caption_filter *f)
{
	const char *text_name;
	const char *library = filter_resolve_library(f);

	if (!f->model_path[0]) {
		PC_LOG_INFO("filter id=%s: no model set; captions stay off", f->id);
		return;
	}

	if (!library[0]) {
		PC_LOG_INFO("filter id=%s: no runtime found (set the library path)", f->id);
		return;
	}

	if (!f->text_source)
		filter_resolve_text(f);

	text_name = f->text_source ? obs_source_get_name(f->text_source) : f->text_name;
	{
		pc_worker_config config = {0};
		char effective_device[48] = "";

		if (f->device[0]) {
			snprintf(effective_device, sizeof(effective_device), "%s", f->device);
		} else {
			pc_pk_device devs[32];
			int count = pc_pk_devices(library, devs, 32);
			int i;

			for (i = 0; i < count; ++i) {
				if (strcmp(devs[i].type, "gpu") == 0) {
					snprintf(effective_device, sizeof(effective_device), "%s",
						 devs[i].name);
					break;
				}
			}
			if (!effective_device[0]) {
				for (i = 0; i < count; ++i) {
					if (strcmp(devs[i].type, "igpu") == 0) {
						snprintf(effective_device, sizeof(effective_device),
							 "%s", devs[i].name);
						break;
					}
				}
			}
		}
		config.library_path = library;
		config.model_path = f->model_path;
		config.device = effective_device;
		config.allow_device_reset = pc_worker_active_count() == 0 ? 1 : 0;
		config.notify = filter_notify_properties;
		config.notify_user = f;
		config.wake_event = f->wake_event;
		config.language = f->language;
		config.text_name = text_name;
		config.srt_path = f->srt_path;
		config.component = f->component;
		config.vad_path = f->vad_path;
		config.diar_path = f->diar_path;
		config.speaker_path = f->speaker_path;
		config.speaker_threshold = f->speaker_threshold;
		config.lines = f->caption_lines;
		config.max_segment_seconds = f->max_segment_seconds;
		config.srt_offset_s = f->srt_offset_s;
		config.labels_enabled = f->labels_enabled;
		config.diar_latency = f->diar_latency;

		f->worker = pc_worker_start(f->ring, f->sample_rate, &config);
	}
	if (!f->worker)
		PC_LOG_INFO("filter id=%s: could not start the transcription worker", f->id);
	else
		PC_LOG_INFO("filter id=%s: worker started (model=%s runtime=%s)", f->id,
			    f->model_path, library);
}

/* Grab (or create) the text source. Called on activation and after a settings
 * change, never from the audio thread. */
static void filter_resolve_text(struct caption_filter *f)
{
	bool created = false;

	if (f->text_source)
		return;

	f->text_source = pc_text_resolve(f->text_name, DEFAULT_TEXT_SOURCE, &created);
	if (f->text_source)
		PC_LOG_INFO("filter id=%s writes captions to '%s'%s", f->id,
			    obs_source_get_name(f->text_source), created ? " (created)" : "");
}

static void *filter_create(obs_data_t *settings, obs_source_t *source)
{
	struct caption_filter *f = bzalloc(sizeof(*f));
	const char *stored;
	obs_source_t *parent;
	const char *name;

	f->source = source;
	f->settings = settings;
	obs_data_addref(settings);

	/* Saved with the filter, so the same text source is used after a restart. */
	stored = obs_data_get_string(settings, "instance_id");
	if (stored && *stored) {
		snprintf(f->id, sizeof(f->id), "%s", stored);
	} else {
		snprintf(f->id, sizeof(f->id), "pc-%p", (void *)source);
		obs_data_set_string(settings, "instance_id", f->id);
	}

	stored = obs_data_get_string(settings, "caption_text_source");
	snprintf(f->text_name, sizeof(f->text_name), "%s",
		 (stored && *stored) ? stored : DEFAULT_TEXT_SOURCE);

	stored = obs_data_get_string(settings, "model_path");
	snprintf(f->model_path, sizeof(f->model_path), "%s", stored ? stored : "");
	stored = obs_data_get_string(settings, "library_path");
	snprintf(f->library_path, sizeof(f->library_path), "%s", stored ? stored : "");
	stored = obs_data_get_string(settings, "device");
	snprintf(f->device, sizeof(f->device), "%s", stored ? stored : "");
	stored = obs_data_get_string(settings, "language");
	snprintf(f->language, sizeof(f->language), "%s", (stored && *stored) ? stored : "en");
	f->caption_lines = (int)obs_data_get_int(settings, "caption_lines");
	f->max_segment_seconds = (int)obs_data_get_int(settings, "max_segment_seconds");
	stored = obs_data_get_string(settings, "srt_path");
	snprintf(f->srt_path, sizeof(f->srt_path), "%s", stored ? stored : "");
	f->srt_offset_s = obs_data_get_double(settings, "srt_offset_s");
	stored = obs_data_get_string(settings, "model_component");
	snprintf(f->component, sizeof(f->component), "%s", stored ? stored : "");
	stored = obs_data_get_string(settings, "vad_path");
	snprintf(f->vad_path, sizeof(f->vad_path), "%s", stored ? stored : "");
	stored = obs_data_get_string(settings, "diar_path");
	snprintf(f->diar_path, sizeof(f->diar_path), "%s", stored ? stored : "");
	stored = obs_data_get_string(settings, "speaker_path");
	snprintf(f->speaker_path, sizeof(f->speaker_path), "%s", stored ? stored : "");
	f->speaker_threshold = (float)obs_data_get_double(settings, "speaker_threshold");
	f->labels_enabled = obs_data_get_bool(settings, "labels_enabled");
	f->diar_latency = (int)obs_data_get_int(settings, "diar_latency");

	/* For a filter, `source` is the filter's own source object: its name is
	 * "Parakeet Captions", not the source the filter is attached to. */
	parent = obs_filter_get_parent(source);
	name = parent ? obs_source_get_name(parent) : NULL;
	f->source_name = bstrdup(name ? name : "");

	if (!parent)
		PC_LOG_INFO("filter id=%s created before it has a parent source", f->id);

	f->wake_event = CreateEventW(NULL, FALSE, FALSE, NULL);
	f->ring = pc_ring_create(TAP_CAPACITY_FRAMES);
	f->scratch = bmalloc(TAP_SCRATCH_FRAMES * sizeof(float));
	if (!f->ring || !f->scratch) {
		PC_LOG_INFO("filter id=%s could not allocate the audio tap", f->id);
		pc_ring_destroy(f->ring);
		f->ring = NULL;
		bfree(f->scratch);
		f->scratch = NULL;
		if (f->wake_event) {
			CloseHandle(f->wake_event);
			f->wake_event = NULL;
		}
	}

	PC_LOG_INFO("filter created id=%s source=%s", f->id, f->source_name);
	return f;
}

static void filter_clear_text(struct caption_filter *f)
{
	if (!f->text_source)
		return;

	pc_text_set(f->text_source, "");
	obs_source_release(f->text_source);
	f->text_source = NULL;
}

static void filter_destroy(void *data)
{
	struct caption_filter *f = data;
	if (!f)
		return;

	PC_LOG_INFO("filter destroyed id=%s callbacks=%llu frames=%llu", f->id,
		    (unsigned long long)f->callbacks,
		    (unsigned long long)f->frames_seen);

	/* Close the model manager before stopping the worker it reads. */
	pc_manager_dialog_filter_gone(f);

	filter_clear_text(f);
	filter_stop_worker(f);
	if (f->wake_event) {
		CloseHandle(f->wake_event);
		f->wake_event = NULL;
	}
	pc_ring_destroy(f->ring);
	bfree(f->scratch);
	bfree(f->source_name);
	if (f->settings)
		obs_data_release(f->settings);
	bfree(f);
}

static void filter_activate(void *data)
{
	struct caption_filter *f = data;
	if (!f)
		return;

	f->active = true;

	/* The parent is not set yet during create(), so resolve it here. */
	{
		obs_source_t *parent = obs_filter_get_parent(f->source);
		const char *name = parent ? obs_source_get_name(parent) : NULL;
		if (name && *name && (!f->source_name || strcmp(f->source_name, name) != 0)) {
			bfree(f->source_name);
			f->source_name = bstrdup(name);
			PC_LOG_INFO("filter id=%s attached to source '%s'", f->id, f->source_name);
		}
	}

	filter_resolve_text(f);

	{
		const struct audio_output_info *info = audio_output_get_info(obs_get_audio());
		f->sample_rate = info ? (int)info->samples_per_sec : 48000;
		PC_LOG_INFO("filter id=%s: OBS mix %d Hz, format %d", f->id, f->sample_rate,
			    info ? (int)info->format : -1);
	}

	/* Proves the text plumbing without inventing captions: replaced as soon as
	 * the first real line commits. */
	if (f->text_source)
		pc_text_set(f->text_source, obs_module_text("Listening"));

	filter_start_worker(f);
	PC_LOG_INFO("filter id=%s activated (captions -> %s)", f->id, f->text_name);
}

static void filter_deactivate(void *data)
{
	struct caption_filter *f = data;
	if (!f)
		return;

	f->active = false;
	filter_stop_worker(f);
	filter_clear_text(f);
	PC_LOG_INFO("filter id=%s deactivated", f->id);
}

static void filter_remove(void *data, obs_source_t *source)
{
	UNUSED_PARAMETER(source);
	filter_clear_text(data);
}

static void filter_update(void *data, obs_data_t *settings)
{
	struct caption_filter *f = data;
	const char *name;
	bool restart;

	if (!f)
		return;

	name = obs_data_get_string(settings, "caption_text_source");
	if (name && strcmp(f->text_name, name) != 0) {
		snprintf(f->text_name, sizeof(f->text_name), "%s", name);
		filter_clear_text(f);
		PC_LOG_INFO("filter id=%s text source changed to '%s'", f->id, f->text_name);
	}

	name = obs_data_get_string(settings, "model_path");
	restart = strcmp(f->model_path, name ? name : "") != 0;
	snprintf(f->model_path, sizeof(f->model_path), "%s", name ? name : "");

	name = obs_data_get_string(settings, "library_path");
	restart = restart || strcmp(f->library_path, name ? name : "") != 0;
	snprintf(f->library_path, sizeof(f->library_path), "%s", name ? name : "");

	name = obs_data_get_string(settings, "device");
	restart = restart || strcmp(f->device, name ? name : "") != 0;
	snprintf(f->device, sizeof(f->device), "%s", name ? name : "");

	name = obs_data_get_string(settings, "language");
	restart = restart || strcmp(f->language, name ? name : "") != 0;
	snprintf(f->language, sizeof(f->language), "%s", (name && *name) ? name : "en");

	/* Stored as ints so a slider drag does not restart per pixel: only a
	 * changed value does. */
	{
		int lines = (int)obs_data_get_int(settings, "caption_lines");
		int seconds = (int)obs_data_get_int(settings, "max_segment_seconds");
		restart = restart || lines != f->caption_lines || seconds != f->max_segment_seconds;
		f->caption_lines = lines;
		f->max_segment_seconds = seconds;
	}

	name = obs_data_get_string(settings, "srt_path");
	restart = restart || strcmp(f->srt_path, name ? name : "") != 0;
	snprintf(f->srt_path, sizeof(f->srt_path), "%s", name ? name : "");

	name = obs_data_get_string(settings, "model_component");
	restart = restart || strcmp(f->component, name ? name : "") != 0;
	snprintf(f->component, sizeof(f->component), "%s", name ? name : "");

	name = obs_data_get_string(settings, "vad_path");
	restart = restart || strcmp(f->vad_path, name ? name : "") != 0;
	snprintf(f->vad_path, sizeof(f->vad_path), "%s", name ? name : "");

	name = obs_data_get_string(settings, "diar_path");
	restart = restart || strcmp(f->diar_path, name ? name : "") != 0;
	snprintf(f->diar_path, sizeof(f->diar_path), "%s", name ? name : "");

	name = obs_data_get_string(settings, "speaker_path");
	restart = restart || strcmp(f->speaker_path, name ? name : "") != 0;
	snprintf(f->speaker_path, sizeof(f->speaker_path), "%s", name ? name : "");
	{
		float threshold = (float)obs_data_get_double(settings, "speaker_threshold");
		restart = restart || threshold != f->speaker_threshold;
		f->speaker_threshold = threshold;
	}

	{
		int labels = obs_data_get_bool(settings, "labels_enabled") ? 1 : 0;
		int latency = (int)obs_data_get_int(settings, "diar_latency");

		restart = restart || labels != f->labels_enabled || latency != f->diar_latency;
		f->labels_enabled = labels;
		f->diar_latency = latency;
	}

	{
		double offset = obs_data_get_double(settings, "srt_offset_s");
		restart = restart || offset != f->srt_offset_s;
		f->srt_offset_s = offset;
	}

	if (f->active && restart) {
		filter_stop_worker(f);
		filter_resolve_text(f);
		filter_start_worker(f);
		PC_LOG_INFO("filter id=%s settings applied (worker restarted)", f->id);
	} else if (f->active) {
		/* OBS calls update for many reasons; do not restart the worker (and
		 * reload the model) unless a value actually changed. */
		filter_resolve_text(f);
	}
}

static struct obs_audio_data *filter_audio(void *data, struct obs_audio_data *audio)
{
	struct caption_filter *f = data;
	float *planes[MAX_AV_PLANES];
	int channels = 0, c;
	size_t off = 0;

	if (!f || !audio)
		return audio;

	f->callbacks++;
	f->frames_seen += audio->frames;

	/* Downmix and hand the audio to the worker. Nothing here allocates, locks,
	 * or touches OBS state: this runs on the audio thread. */
	if (f->ring && f->scratch) {
		for (c = 0; c < MAX_AV_PLANES; ++c) {
			planes[c] = (float *)audio->data[c];
			if (planes[c])
				channels = c + 1;
		}

		while (channels > 0 && off < audio->frames) {
			float *shifted[MAX_AV_PLANES];
			size_t n = audio->frames - off;

			if (n > TAP_SCRATCH_FRAMES)
				n = TAP_SCRATCH_FRAMES;

			for (c = 0; c < channels; ++c)
				shifted[c] = planes[c] ? planes[c] + off : NULL;

			pc_downmix(f->scratch, shifted, channels, n);
			if (pc_ring_write(f->ring, f->scratch, n) > 0 && f->wake_event)
				SetEvent(f->wake_event);
			off += n;
		}
	}

	/* Rate-limited so a 10 ms audio tick cannot flood the log. */
	if ((f->callbacks % 500) == 0)
		PC_LOG_DEBUG("filter id=%s callbacks=%llu frames=%llu dropped=%llu", f->id,
			     (unsigned long long)f->callbacks,
			     (unsigned long long)f->frames_seen,
			     (unsigned long long)pc_ring_dropped(f->ring));

	return audio;
}

static bool enum_text_sources(void *param, obs_source_t *source)
{
	obs_property_t *list = param;
	const char *id = obs_source_get_id(source);
	const char *name = obs_source_get_name(source);

	if (!id || !name || !*name)
		return true;

	if (strcmp(id, "text_gdiplus_v3") == 0 || strcmp(id, "text_gdiplus_v2") == 0 ||
	    strcmp(id, "text_ft2_source_v2") == 0)
		obs_property_list_add_string(list, name, name);

	return true;
}

/* Adds an info row and states its colour explicitly: normal for neutral state,
 * warning/error only for failures. */
static void add_info(obs_properties_t *props, const char *name, const char *text, pc_severity sev)
{
	obs_property_t *p = obs_properties_add_text(props, name, text, OBS_TEXT_INFO);

	obs_property_text_set_info_type(p, sev == PC_SEV_ERROR   ? OBS_TEXT_INFO_ERROR
					   : sev == PC_SEV_WARNING ? OBS_TEXT_INFO_WARNING
								   : OBS_TEXT_INFO_NORMAL);
}

/* --- Model manager dialog entry point ---------------------------------- */

static void filter_apply_model(void *user, const char *full_path)
{
	struct caption_filter *f = user;

	if (!f || !f->settings || !full_path)
		return;
	obs_data_set_string(f->settings, "model_path", full_path);
	obs_source_update(f->source, f->settings);
	PC_LOG_INFO("filter id=%s: model manager selected '%s'", f->id, full_path);
}

static void *filter_get_worker(void *user)
{
	struct caption_filter *f = user;
	return f ? f->worker : NULL;
}

static const char *filter_get_model_path(void *user)
{
	struct caption_filter *f = user;
	return (f && f->model_path[0]) ? f->model_path : "";
}

static bool open_model_manager_clicked(obs_properties_t *props, obs_property_t *property,
				       void *data)
{
	pc_manager_hooks hooks;

	UNUSED_PARAMETER(props);
	UNUSED_PARAMETER(property);

	hooks.user = data;
	hooks.apply_model = filter_apply_model;
	hooks.get_worker = filter_get_worker;
	hooks.get_model_path = filter_get_model_path;
	pc_manager_dialog_open(&hooks);
	return false;
}

static int catalogue_has(pc_model_entry *entries, int count, const char *name)
{
	int i;

	for (i = 0; i < count; ++i)
		if (strcmp(entries[i].path, name) == 0)
			return 1;
	return 0;
}

/* One-line state summary for the native pane: how many catalogue models are
 * on disk, plus local files not in the catalogue. The list itself lives in the
 * model manager dialog. */
static void model_summary_text(char *out, size_t len)
{
	pc_model_entry entries[256];
	pc_local_file locals[128];
	int count = pc_models_snapshot(entries, 256);
	int local_count = pc_model_local_files(locals, 128);
	int downloaded = 0, i, local_only = 0;
	int loading = pc_models_is_loading();
	char err[256] = {0};

	for (i = 0; i < count; ++i)
		if (pc_model_local_brief(entries[i].path) == PC_LOCAL_PRESENT)
			downloaded++;
	for (i = 0; i < local_count; ++i)
		if (!catalogue_has(entries, count, locals[i].name))
			local_only++;

	if (count == 0) {
		if (loading)
			snprintf(out, len, obs_module_text("ModelSummaryFetching"), local_only);
		else {
			pc_models_error_copy(err, sizeof(err));
			if (err[0])
				snprintf(out, len, obs_module_text("ModelSummaryUnavailable"),
					 local_only);
			else
				snprintf(out, len, obs_module_text("ModelSummaryEmpty"),
					 local_only);
		}
	} else if (local_only > 0) {
		snprintf(out, len, obs_module_text("ModelSummary"), downloaded, count, local_only);
	} else {
		snprintf(out, len, obs_module_text("ModelSummaryPlain"), downloaded, count);
	}
}

/* Looks a property up by name across groups. Group children live in their own
 * obs_properties_t, and callbacks receive the topmost object, so
 * obs_properties_get() alone cannot reach them. */
static obs_property_t *find_prop(obs_properties_t *props, const char *name)
{
	obs_property_t *p;

	if (!props || !name)
		return NULL;

	for (p = obs_properties_first(props); p;) {
		const char *pname = obs_property_name(p);

		if (pname && strcmp(pname, name) == 0)
			return p;

		if (obs_property_get_type(p) == OBS_PROPERTY_GROUP) {
			obs_properties_t *child = obs_property_group_content(p);
			obs_property_t *hit = child ? find_prop(child, name) : NULL;

			if (hit)
				return hit;
		}
		if (!obs_property_next(&p))
			break;
	}
	return NULL;
}

static bool device_is_cpu(const char *name)
{
	return name && _stricmp(name, "cpu") == 0;
}

static int device_type_is(const char *lib, const char *name, const char *want)
{
	pc_pk_device devs[32];
	int count, i;

	if (!lib || !name || !*name)
		return 0;
	count = pc_pk_devices(lib, devs, 32);
	for (i = 0; i < count; ++i)
		if (strcmp(devs[i].name, name) == 0)
			return strcmp(devs[i].type, want) == 0;
	return 0;
}

static int auto_targets_igpu(const char *lib)
{
	pc_pk_device devs[32];
	int count = pc_pk_devices(lib, devs, 32);
	int has_igpu = 0, i;

	for (i = 0; i < count; ++i) {
		if (strcmp(devs[i].type, "gpu") == 0)
			return 0;
		if (strcmp(devs[i].type, "igpu") == 0)
			has_igpu = 1;
	}
	return has_igpu;
}

static const char *device_hint_key(const char *lib, const char *selected, pc_severity *sev)
{
	if (device_is_cpu(selected)) {
		if (sev)
			*sev = PC_SEV_WARNING;
		return "DeviceHintCpu";
	}
	if (selected && *selected) {
		if (device_type_is(lib, selected, "igpu")) {
			if (sev)
				*sev = PC_SEV_WARNING;
			return "DeviceHintIgpu";
		}
	} else if (auto_targets_igpu(lib)) {
		if (sev)
			*sev = PC_SEV_WARNING;
		return "DeviceHintIgpu";
	}
	if (sev)
		*sev = PC_SEV_NORMAL;
	return "DeviceHint";
}

static void device_hint_update(obs_properties_t *props, const char *lib, const char *selected)
{
	obs_property_t *hint = find_prop(props, "device_hint");
	pc_severity sev;
	const char *key;

	if (!hint)
		return;
	key = device_hint_key(lib, selected, &sev);
	obs_property_set_description(hint, obs_module_text(key));
	obs_property_text_set_info_type(hint, sev == PC_SEV_WARNING ? OBS_TEXT_INFO_WARNING
								: OBS_TEXT_INFO_NORMAL);
}

static pc_severity device_active_text(struct caption_filter *f, char *out, size_t len)
{
	const char *cur = (f && f->worker) ? pc_worker_device(f->worker) : "";
	const char *lib = f ? filter_resolve_library(f) : "";
	bool cpu_active = device_is_cpu(cur);
	bool igpu_active = !cpu_active && cur && *cur && device_type_is(lib, cur, "igpu");

	if (cur && *cur) {
		if (cpu_active)
			snprintf(out, len, obs_module_text("DeviceActiveCpu"), "CPU");
		else if (igpu_active)
			snprintf(out, len, obs_module_text("DeviceActiveIgpu"), cur);
		else
			snprintf(out, len, obs_module_text("DeviceActive"), cur);
	} else {
		snprintf(out, len, "%s", obs_module_text("DeviceActiveNone"));
	}
	return (cpu_active || igpu_active) ? PC_SEV_WARNING : PC_SEV_NORMAL;
}

/* Refresh the hint and active-device rows in place: OBS re-renders the
 * existing properties object instead of calling get_properties again. */
static bool device_modified(void *priv, obs_properties_t *props, obs_property_t *property,
			    obs_data_t *settings)
{
	struct caption_filter *f = priv;
	const char *selected = settings ? obs_data_get_string(settings, "device") : NULL;
	const char *lib = f ? filter_resolve_library(f) : "";
	obs_property_t *active;
	char text[240];
	pc_severity sev;

	UNUSED_PARAMETER(property);

	if (!selected)
		selected = (f && f->settings) ? obs_data_get_string(f->settings, "device") : "";
	device_hint_update(props, lib, selected);

	active = find_prop(props, "device_active");
	if (active) {
		sev = device_active_text(f, text, sizeof(text));
		obs_property_set_description(active, text);
		obs_property_text_set_info_type(active, sev == PC_SEV_WARNING
								? OBS_TEXT_INFO_WARNING
								: OBS_TEXT_INFO_NORMAL);
	}
	return true;
}

/* The four label-only settings are pointless with labels off, so they follow
 * the checkbox instead of sitting there looking required. */
static bool labels_modified(obs_properties_t *props, obs_property_t *property,
			    obs_data_t *settings)
{
	static const char *names[] = {"diar_path", "speaker_path", "speaker_threshold",
				      "diar_latency"};
	bool on = obs_data_get_bool(settings, "labels_enabled");
	size_t i;

	UNUSED_PARAMETER(property);

	for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
		obs_property_t *p = find_prop(props, names[i]);

		if (p)
			obs_property_set_enabled(p, on);
	}
	return true;
}



static obs_properties_t *filter_get_properties(void *data)
{
	obs_properties_t *props = obs_properties_create();
	struct caption_filter *f = data;
	char buf[600];

	/* Model ---------------------------------------------------------------- */
	{
		obs_properties_t *g = obs_properties_create();
		obs_property_t *component;

		obs_properties_add_path(g, "model_path", obs_module_text("ModelPath"),
					OBS_PATH_FILE, obs_module_text("ModelFilter"), NULL);
		add_info(g, "model_path_hint", obs_module_text("ModelPathHint"), PC_SEV_NORMAL);
		obs_properties_add_path(g, "library_path", obs_module_text("LibraryPath"),
					OBS_PATH_FILE, obs_module_text("LibraryFilter"), NULL);
		{
			obs_property_t *device = obs_properties_add_list(
				g, "device", obs_module_text("DeviceLabel"),
				OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
			const char *lib = filter_resolve_library(f);
			const char *current = (f && f->settings)
						      ? obs_data_get_string(f->settings, "device")
						      : "";
			bool current_found;
			pc_pk_device devs[32];
			int count, i;

			if (!current)
				current = "";
			current_found = !*current || device_is_cpu(current);
			obs_property_list_add_string(device, obs_module_text("DeviceAuto"), "");
			count = pc_pk_devices(lib, devs, 32);
			for (i = 0; i < count; ++i) {
				char label[240];

				if (strcmp(devs[i].type, "gpu") != 0 &&
				    strcmp(devs[i].type, "igpu") != 0)
					continue;
				if (devs[i].description[0])
					snprintf(label, sizeof(label), "%s — %s", devs[i].name,
						 devs[i].description);
				else
					snprintf(label, sizeof(label), "%s", devs[i].name);
				obs_property_list_add_string(device, label, devs[i].name);
				if (strcmp(current, devs[i].name) == 0)
					current_found = true;
			}
			/* Keep CPU last and clearly marked: it is a troubleshooting
			 * fallback, not a device fast enough for live captions. */
			obs_property_list_add_string(device, obs_module_text("DeviceCpu"), "cpu");
			if (!current_found)
				obs_property_list_add_string(device, current, current);
			obs_property_set_long_description(device, obs_module_text("DeviceHelp"));
			obs_property_set_modified_callback2(device, device_modified, f);
			{
				pc_severity hint_sev;
				const char *hint_key = device_hint_key(lib, current, &hint_sev);

				add_info(g, "device_hint", obs_module_text(hint_key), hint_sev);
			}
			{
				char active[240];
				pc_severity sev = device_active_text(f, active, sizeof(active));

				add_info(g, "device_active", active, sev);
			}
		}
		component = obs_properties_add_list(g, "model_component",
						    obs_module_text("ModelComponent"),
						    OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
		obs_property_list_add_string(component, obs_module_text("ComponentAuto"), "");
		obs_property_list_add_string(component, "asr", "asr");
		obs_property_set_long_description(component, obs_module_text("ComponentHelp"));
		{
			char dir[512];
			char folder[620];

			pc_models_dir(dir, sizeof(dir));
			snprintf(folder, sizeof(folder), "%s: %s",
				 obs_module_text("ModelFolderLabel"), dir);
			add_info(g, "model_dir", folder, PC_SEV_NORMAL);
		}
		obs_properties_add_group(props, "group_model", obs_module_text("GroupModel"),
					 OBS_GROUP_NORMAL, g);
	}

	/* Captioning ----------------------------------------------------------- */
	{
		obs_properties_t *g = obs_properties_create();
		obs_property_t *source_list;

		/* A dropdown, not a text field: OBS fires update on every keystroke of
		 * a text property, and creating a source per character litters the
		 * scene. */
		source_list = obs_properties_add_list(g, "caption_text_source",
						      obs_module_text("CaptionTextSource"),
						      OBS_COMBO_TYPE_LIST,
						      OBS_COMBO_FORMAT_STRING);
		obs_property_list_add_string(source_list, obs_module_text("AutoCreateText"), "");
		obs_enum_sources(enum_text_sources, source_list);

		obs_properties_add_text(g, "language", obs_module_text("Language"),
					OBS_TEXT_DEFAULT);
		obs_properties_add_int_slider(g, "caption_lines", obs_module_text("CaptionLines"),
					      1, 5, 1);
		obs_properties_add_int_slider(g, "max_segment_seconds",
					      obs_module_text("MaxSegment"), 2, 30, 1);
		obs_properties_add_path(g, "vad_path", obs_module_text("VadPath"),
					OBS_PATH_FILE, obs_module_text("ModelFilter"), NULL);
		obs_properties_add_group(props, "group_caption", obs_module_text("GroupCaption"),
					 OBS_GROUP_NORMAL, g);
	}

	/* Speaker labels ------------------------------------------------------- */
	{
		obs_properties_t *g = obs_properties_create();
		obs_property_t *labels, *diar, *speaker, *threshold, *latency;
		bool on = f ? f->labels_enabled != 0 : false;

		labels = obs_properties_add_bool(g, "labels_enabled",
						 obs_module_text("LabelsEnabled"));
		obs_property_set_modified_callback(labels, labels_modified);
		add_info(g, "labels_latency_hint", obs_module_text("LabelsLatencyHint"),
			 PC_SEV_WARNING);

		diar = obs_properties_add_path(g, "diar_path", obs_module_text("DiarPath"),
					       OBS_PATH_FILE, obs_module_text("ModelFilter"),
					       NULL);
		speaker = obs_properties_add_path(g, "speaker_path",
						  obs_module_text("SpeakerPath"), OBS_PATH_FILE,
						  obs_module_text("ModelFilter"), NULL);
		threshold = obs_properties_add_float_slider(
			g, "speaker_threshold", obs_module_text("SpeakerThreshold"), 0.30, 0.95,
			0.01);
		latency = obs_properties_add_list(g, "diar_latency",
						  obs_module_text("DiarLatency"),
						  OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
		obs_property_list_add_int(latency, obs_module_text("LatencyModel"), 0);
		obs_property_list_add_int(latency, obs_module_text("LatencyLow"), 1);
		obs_property_list_add_int(latency, obs_module_text("LatencyVeryLow"), 2);
		obs_property_list_add_int(latency, obs_module_text("LatencyUltraLow"), 3);

		/* Disabled until the checkbox says otherwise, including on first open
		 * (OBS does not run modified callbacks for initial display). */
		obs_property_set_enabled(diar, on);
		obs_property_set_enabled(speaker, on);
		obs_property_set_enabled(threshold, on);
		obs_property_set_enabled(latency, on);

		add_info(g, "speaker_manager_hint", obs_module_text("SpeakerManagerHint"),
			 PC_SEV_NORMAL);
		obs_properties_add_group(props, "group_labels", obs_module_text("GroupLabels"),
					 OBS_GROUP_NORMAL, g);
	}

	/* Subtitles ------------------------------------------------------------ */
	{
		obs_properties_t *g = obs_properties_create();

		obs_properties_add_path(g, "srt_path", obs_module_text("SrtPath"),
					OBS_PATH_FILE_SAVE, obs_module_text("SrtFilter"),
					NULL);
		obs_properties_add_float_slider(g, "srt_offset_s",
						obs_module_text("SrtOffset"), -30.0, 30.0, 0.5);
		obs_properties_add_group(props, "group_subtitles",
					 obs_module_text("GroupSubtitles"), OBS_GROUP_NORMAL, g);
	}

	/* Model manager -------------------------------------------------------- */
	{
		obs_properties_t *g = obs_properties_create();
		char summary[420];

		model_summary_text(summary, sizeof(summary));
		add_info(g, "model_manager_summary", summary, PC_SEV_NORMAL);
		obs_properties_add_button2(g, "open_model_manager",
					   obs_module_text("OpenModelManager"),
					   open_model_manager_clicked, f);
		obs_properties_add_group(props, "group_models", obs_module_text("GroupModels"),
					 OBS_GROUP_NORMAL, g);
	}

	/* Status: four labelled rows, colour only for failures ----------------- */
	{
		obs_properties_t *g = obs_properties_create();
		char line[620];
		pc_download *dl = pc_models_active();
		pc_severity sev;

		pc_status_capture(line, sizeof(line), f && f->worker && f->active,
				  f ? f->source_name : NULL);
		add_info(g, "capture_state", line, PC_SEV_NORMAL);

		if (f && f->worker)
			snprintf(line, sizeof(line), "Mode: %s", pc_worker_mode(f->worker));
		else
			snprintf(line, sizeof(line), "Mode: -");
		add_info(g, "mode_state", line, PC_SEV_NORMAL);

		if (f && f->worker)
			snprintf(line, sizeof(line), "Status: %s", pc_worker_status(f->worker));
		else
			snprintf(line, sizeof(line), "Status: %s", obs_module_text("StatusIdle"));
		add_info(g, "status", line, PC_SEV_NORMAL);

		if (dl) {
			char message[400];

			pc_download_message(dl, message, sizeof(message));
			sev = pc_status_download(buf, sizeof(buf), 1, pc_download_state(dl),
						 pc_download_bytes(dl), pc_download_total(dl),
						 message);
		} else {
			sev = pc_status_download(buf, sizeof(buf), 0, PC_DL_RUNNING, 0, 0, "");
		}
		add_info(g, "download_status", buf, sev);

		obs_properties_add_group(props, "group_status", obs_module_text("GroupStatus"),
					 OBS_GROUP_NORMAL, g);
	}

	return props;
}

struct obs_source_info parakeet_caption_filter_info = {
	.id = "parakeet_captions_filter",
	.type = OBS_SOURCE_TYPE_FILTER,
	.output_flags = OBS_SOURCE_AUDIO,
	.get_name = filter_get_name,
	.create = filter_create,
	.destroy = filter_destroy,
	.get_defaults = filter_defaults,
	.get_properties = filter_get_properties,
	.update = filter_update,
	.activate = filter_activate,
	.deactivate = filter_deactivate,
	.filter_audio = filter_audio,
	.filter_remove = filter_remove,
};
