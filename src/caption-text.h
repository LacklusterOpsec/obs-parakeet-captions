#pragma once

#include <obs-module.h>

/*
 * Caption text goes into a standard OBS Text (GDI+) source rather than a custom
 * renderer: word wrap, outline, shadow, background, alignment and DPI handling
 * all come from OBS. This mirrors how obs-localvocal presents subtitles and
 * keeps the plugin free of font layout code.
 */

/* Returns a new reference to the caption text source.
 *
 * `selected` is the name from the filter properties (empty means auto). When a
 * selected name no longer exists the plugin falls back to `fallback` instead of
 * resurrecting a stale name as a new source, and creates the fallback if that is
 * missing too. `created` reports whether a source was created.
 * Caller must obs_source_release() the result. NULL if creation failed. */
obs_source_t *pc_text_resolve(const char *selected, const char *fallback, bool *created);

/* Replaces the source's whole caption text. No-op on NULL. */
void pc_text_set(obs_source_t *text_source, const char *text);
