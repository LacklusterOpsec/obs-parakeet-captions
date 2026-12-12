#pragma once

#include <obs-module.h>
#include <plugin-support.h>

/* INFO for lifecycle events the user may need to see, DEBUG for anything that
 * happens on the audio thread (rate-limited by the caller, never per block).
 * obs_log() already prefixes the plugin name, so these add none. */
#define PC_LOG_INFO(...) obs_log(LOG_INFO, __VA_ARGS__)
#define PC_LOG_DEBUG(...) obs_log(LOG_DEBUG, __VA_ARGS__)

/* Registers an audio filter on any OBS source. Never alters the audio. */
extern struct obs_source_info parakeet_caption_filter_info;

/* Renders the rolling caption lines produced by one or more filters. */
extern struct obs_source_info parakeet_caption_display_info;
