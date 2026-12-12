/*
 * parakeet_captions_filter - audio tap on any OBS source.
 *
 * The filter's only job in this stage is to exist, own its per-instance state
 * and be a well-behaved pass-through: OBS hands us planar float audio and gets
 * the same struct back untouched. Speech capture and transcription attach to
 * filter_audio() later (see openspec tasks group 3/4).
 */

#include <obs-module.h>
#include <plugin-support.h>
#include <util/platform.h>

#include "parakeet-common.h"

struct caption_filter {
	obs_source_t *source;
	char id[64];          /* stable across restarts, saved in settings */
	char *source_name;    /* the OBS source this filter sits on */
	uint64_t callbacks;   /* audio callbacks seen */
	uint64_t frames_seen; /* audio frames seen */
};

static const char *filter_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return obs_module_text("FilterName");
}

static void *filter_create(obs_data_t *settings, obs_source_t *source)
{
	struct caption_filter *f = bzalloc(sizeof(*f));
	const char *stored;

	f->source = source;

	/* Saved with the filter, so a display source can keep pointing at the same
	 * caption stream after OBS restarts. */
	stored = obs_data_get_string(settings, "instance_id");
	if (stored && *stored) {
		snprintf(f->id, sizeof(f->id), "%s", stored);
	} else {
		snprintf(f->id, sizeof(f->id), "pc-%p", (void *)source);
		obs_data_set_string(settings, "instance_id", f->id);
	}

	{
		const char *name = obs_source_get_name(source);
		f->source_name = bstrdup(name ? name : "");
	}

	PC_LOG_INFO("filter created id=%s source=%s", f->id, f->source_name);
	return f;
}

static void filter_destroy(void *data)
{
	struct caption_filter *f = data;
	if (!f)
		return;

	PC_LOG_INFO("filter destroyed id=%s callbacks=%llu frames=%llu", f->id,
		    (unsigned long long)f->callbacks,
		    (unsigned long long)f->frames_seen);

	bfree(f->source_name);
	bfree(f);
}

static struct obs_audio_data *filter_audio(void *data, struct obs_audio_data *audio)
{
	struct caption_filter *f = data;

	if (!f || !audio)
		return audio;

	f->callbacks++;
	f->frames_seen += audio->frames;

	/* Rate-limited so a 10 ms audio tick cannot flood the log. */
	if ((f->callbacks % 500) == 0)
		PC_LOG_DEBUG("filter id=%s callbacks=%llu frames=%llu", f->id,
			     (unsigned long long)f->callbacks,
			     (unsigned long long)f->frames_seen);

	/* Group 3 copies the non-NULL planes into the ring buffer here. Until
	 * then the filter is a pure pass-through. */
	return audio;
}

static obs_properties_t *filter_get_properties(void *data)
{
	UNUSED_PARAMETER(data);
	return obs_properties_create();
}

struct obs_source_info parakeet_caption_filter_info = {
	.id = "parakeet_captions_filter",
	.type = OBS_SOURCE_TYPE_FILTER,
	.output_flags = OBS_SOURCE_AUDIO,
	.get_name = filter_get_name,
	.create = filter_create,
	.destroy = filter_destroy,
	.get_properties = filter_get_properties,
	.filter_audio = filter_audio,
};
