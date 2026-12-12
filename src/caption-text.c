/*
 * caption-text.c - keep captions in a plain OBS text source.
 *
 * OBS owns the rendering; this module owns only two things: making sure a
 * suitable source exists in the current scene, and replacing its text.
 */

#include <obs-module.h>
#include <obs.h>
#include <obs-frontend-api.h>
#include <plugin-support.h>

#include "caption-text.h"
#include "parakeet-common.h"

#define DEFAULT_TEXT_SOURCE "Parakeet Captions"

static void apply_caption_defaults(obs_source_t *source)
{
	obs_data_t *settings = obs_source_get_settings(source);
	obs_data_t *font;

	obs_data_set_bool(settings, "read_from_file", false);
	obs_data_set_bool(settings, "word_wrap", true);
	obs_data_set_bool(settings, "extents", true);
	obs_data_set_int(settings, "extents_cx", 1500);
	obs_data_set_int(settings, "extents_cy", 230);
	obs_data_set_bool(settings, "outline", true);
	obs_data_set_int(settings, "outline_color", 4278190080);
	obs_data_set_int(settings, "outline_size", 7);

	font = obs_data_create();
	obs_data_set_string(font, "face", "Arial");
	obs_data_set_string(font, "style", "Regular");
	obs_data_set_int(font, "size", 72);
	obs_data_set_int(font, "flags", 0);
	obs_data_set_obj(settings, "font", font);
	obs_data_release(font);

	obs_source_update(source, settings);
	obs_data_release(settings);
}

static void place_in_current_scene(obs_source_t *source)
{
	obs_source_t *scene_source = obs_frontend_get_current_scene();
	obs_scene_t *scene;
	obs_sceneitem_t *item;
	struct obs_transform_info info = {0};
	uint32_t width, height;

	if (!scene_source)
		return;

	scene = obs_scene_from_source(scene_source);
	if (!scene) {
		obs_source_release(scene_source);
		return;
	}

	width = obs_source_get_width(scene_source);
	height = obs_source_get_height(scene_source);

	info.pos.x = (float)width / 2.0f;
	info.pos.y = (float)height - 190.0f;
	info.alignment = OBS_ALIGN_CENTER;
	info.bounds_type = OBS_BOUNDS_SCALE_INNER;
	info.bounds_alignment = OBS_ALIGN_CENTER;
	info.bounds.x = (float)width - 80.0f;
	info.bounds.y = 230.0f;
	info.scale.x = 1.0f;
	info.scale.y = 1.0f;

	item = obs_scene_add(scene, source);
	if (item) {
		obs_sceneitem_set_info2(item, &info);
		obs_sceneitem_set_visible(item, true);
	}

	obs_source_release(scene_source);
}

obs_source_t *pc_text_resolve(const char *selected, const char *fallback, bool *created)
{
	const char *wanted = (selected && *selected) ? selected : fallback;
	obs_source_t *source = obs_get_source_by_name(wanted);

	if (created)
		*created = false;

	if (source)
		return source;

	/* A name that no longer exists must not come back as a new source: that is
	 * how a mistyped or deleted source used to spawn duplicates. */
	if (strcmp(wanted, fallback) != 0) {
		PC_LOG_INFO("text source '%s' not found; falling back to '%s'", wanted, fallback);
		source = obs_get_source_by_name(fallback);
		if (source)
			return source;
		wanted = fallback;
	}

	source = obs_source_create("text_gdiplus_v3", wanted, NULL, NULL);
	if (!source) {
		PC_LOG_INFO("could not create text source '%s'", wanted);
		return NULL;
	}

	apply_caption_defaults(source);
	place_in_current_scene(source);

	if (created)
		*created = true;

	PC_LOG_INFO("created text source '%s'", wanted);
	return source;
}

void pc_text_set(obs_source_t *text_source, const char *text)
{
	obs_data_t *settings;

	if (!text_source)
		return;

	settings = obs_source_get_settings(text_source);
	obs_data_set_bool(settings, "read_from_file", false);
	obs_data_set_string(settings, "text", text ? text : "");
	obs_source_update(text_source, settings);
	obs_data_release(settings);
}
