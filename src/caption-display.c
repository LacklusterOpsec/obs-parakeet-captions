/*
 * parakeet_captions_display - draws the rolling caption lines.
 *
 * Registered as a normal input source with custom drawing. It renders nothing
 * yet: the caption registry and text rendering arrive in tasks group 6. Being
 * registered now means the object shows up in OBS's source list and can be
 * added to a scene while the capture side is built.
 */

#include <obs-module.h>
#include <plugin-support.h>

#include "parakeet-common.h"

struct caption_display {
	obs_source_t *source;
};

static const char *display_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return obs_module_text("DisplayName");
}

static void *display_create(obs_data_t *settings, obs_source_t *source)
{
	struct caption_display *d = bzalloc(sizeof(*d));
	d->source = source;

	PC_LOG_INFO("display created source=%s", obs_source_get_name(source));
	return d;
}

static void display_destroy(void *data)
{
	struct caption_display *d = data;
	if (!d)
		return;

	PC_LOG_INFO("display destroyed source=%s", obs_source_get_name(d->source));
	bfree(d);
}

static uint32_t display_get_width(void *data)
{
	UNUSED_PARAMETER(data);
	return 1920;
}

static uint32_t display_get_height(void *data)
{
	UNUSED_PARAMETER(data);
	return 1080;
}

static void display_video_render(void *data, gs_effect_t *effect)
{
	UNUSED_PARAMETER(data);
	UNUSED_PARAMETER(effect);
	/* Task 6.2 draws committed and partial caption lines here. */
}

static obs_properties_t *display_get_properties(void *data)
{
	UNUSED_PARAMETER(data);
	return obs_properties_create();
}

struct obs_source_info parakeet_caption_display_info = {
	.id = "parakeet_captions_display",
	.type = OBS_SOURCE_TYPE_INPUT,
	.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW,
	.get_name = display_get_name,
	.create = display_create,
	.destroy = display_destroy,
	.get_width = display_get_width,
	.get_height = display_get_height,
	.get_properties = display_get_properties,
	.video_render = display_video_render,
};
