/*
 * parakeet_captions_filter - audio tap on any OBS source.
 *
 * The filter owns its per-instance state, passes audio through untouched, and
 * keeps a standard OBS text source in sync with the caption set. Speech capture
 * and transcription attach to filter_audio() later (tasks group 3/4).
 */

#include <obs-module.h>
#include <media-io/audio-io.h>
#include <plugin-support.h>

#include "parakeet-common.h"
#include "caption-text.h"
#include "audio-ring.h"
#include "audio-tap.h"

#define DEFAULT_TEXT_SOURCE "Parakeet Captions"
#define TAP_CAPACITY_FRAMES (48000 * 4) /* 4 s at 48 kHz */
#define TAP_SCRATCH_FRAMES 8192

struct caption_filter {
	obs_source_t *source;
	char id[64];          /* stable across restarts, saved in settings */
	char *source_name;    /* the OBS source this filter sits on */
	char text_name[160];  /* text source captions are written to */
	obs_source_t *text_source;
	bool active;
	uint64_t callbacks;   /* audio callbacks seen */
	uint64_t frames_seen; /* audio frames seen */
	pc_ring *ring;        /* audio handoff to the transcription worker */
	float *scratch;       /* preallocated downmix buffer (audio thread) */
};

static const char *filter_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return obs_module_text("FilterName");
}

static void filter_defaults(obs_data_t *settings)
{
	obs_data_set_default_string(settings, "caption_text_source", DEFAULT_TEXT_SOURCE);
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

	/* For a filter, `source` is the filter's own source object: its name is
	 * "Parakeet Captions", not the source the filter is attached to. */
	parent = obs_filter_get_parent(source);
	name = parent ? obs_source_get_name(parent) : NULL;
	f->source_name = bstrdup(name ? name : "");

	if (!parent)
		PC_LOG_INFO("filter id=%s created before it has a parent source", f->id);

	f->ring = pc_ring_create(TAP_CAPACITY_FRAMES);
	f->scratch = bmalloc(TAP_SCRATCH_FRAMES * sizeof(float));
	if (!f->ring || !f->scratch) {
		PC_LOG_INFO("filter id=%s could not allocate the audio tap", f->id);
		pc_ring_destroy(f->ring);
		f->ring = NULL;
		bfree(f->scratch);
		f->scratch = NULL;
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

	filter_clear_text(f);
	pc_ring_destroy(f->ring);
	bfree(f->scratch);
	bfree(f->source_name);
	bfree(f);
}

static void filter_activate(void *data)
{
	struct caption_filter *f = data;
	if (!f)
		return;

	f->active = true;
	filter_resolve_text(f);

	/* Proves the text plumbing without inventing captions: replaced as soon as
	 * the first real line commits (tasks group 5). */
	if (f->text_source)
		pc_text_set(f->text_source, obs_module_text("Listening"));

	PC_LOG_INFO("filter id=%s activated (captions -> %s)", f->id, f->text_name);
}

static void filter_deactivate(void *data)
{
	struct caption_filter *f = data;
	if (!f)
		return;

	f->active = false;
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

	if (!f)
		return;

	name = obs_data_get_string(settings, "caption_text_source");
	if (name && strcmp(f->text_name, name) != 0) {
		snprintf(f->text_name, sizeof(f->text_name), "%s", name);
		filter_clear_text(f);
		PC_LOG_INFO("filter id=%s text source changed to '%s'", f->id, f->text_name);
	}

	if (f->active)
		filter_resolve_text(f);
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
			pc_ring_write(f->ring, f->scratch, n);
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

static obs_properties_t *filter_get_properties(void *data)
{
	obs_properties_t *props = obs_properties_create();
	obs_property_t *source_list;
	struct caption_filter *f = data;
	char buf[256];

	/* A dropdown, not a text field: OBS fires `update` on every keystroke of a
	 * text property, and creating a source per character litters the scene. */
	source_list = obs_properties_add_list(props, "caption_text_source",
					      obs_module_text("CaptionTextSource"),
					      OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(source_list, obs_module_text("AutoCreateText"), "");
	obs_enum_sources(enum_text_sources, source_list);

	if (f) {
		snprintf(buf, sizeof(buf), "%s: %s", obs_module_text("AttachedSource"),
			 (f->source_name && *f->source_name) ? f->source_name : "?");
		obs_properties_add_text(props, "attached_source", buf, OBS_TEXT_INFO);
	}

	obs_properties_add_text(props, "status", obs_module_text("StatusPending"),
				OBS_TEXT_INFO);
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
