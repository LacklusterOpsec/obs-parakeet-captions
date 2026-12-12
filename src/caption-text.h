#pragma once

#include <obs-module.h>

/*
 * Caption text goes into a standard OBS Text (GDI+) source rather than a custom
 * renderer: word wrap, outline, shadow, background, alignment and DPI handling
 * all come from OBS. This mirrors how obs-localvocal presents subtitles and
 * keeps the plugin free of font layout code.
 */

/* Returns a new reference to the named text source, creating it and adding it
 * to the current scene when it does not exist. `created` reports which happened.
 * Caller must obs_source_release() the result. NULL if creation failed. */
obs_source_t *pc_text_get_or_create(const char *name, bool *created);

/* Replaces the source's whole caption text. No-op on NULL. */
void pc_text_set(obs_source_t *text_source, const char *text);
