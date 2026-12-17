#pragma once

#include "model-catalog.h"

#include <stddef.h>

/* Per-user model directory:
 * %APPDATA%\obs-studio\plugin_config\obs-parakeet-captions\models */
void pc_models_dir(char *out, size_t len);

/* %APPDATA%\obs-studio\plugin_config\obs-parakeet-captions */
void pc_config_dir(char *out, size_t len);
int pc_model_path(const char *filename, char *out, size_t len);

/* Licence and attribution label for a published file, from the repository's
 * per-family licence map. Never returns NULL. */
const char *pc_model_licence(const char *filename);

/* Heuristic speed/quality estimate (0..10) for a captioning ASR model file.
 * `score` is sqrt(speed * quality), so higher is a better speed/quality
 * balance. Returns 1 and fills *out for known ASR models; returns 0 for helper
 * models (VAD/diarization) and unknown local files. */
typedef struct {
	double speed;
	double quality;
	double score;
} pc_model_rating;

int pc_model_rate(const char *filename, pc_model_rating *out);

typedef enum {
	PC_LOCAL_NONE = 0, /* not downloaded */
	PC_LOCAL_PARTIAL,  /* a .part file exists and can be resumed */
	PC_LOCAL_PRESENT,  /* complete, and matches the published digest */
	PC_LOCAL_MISMATCH, /* complete on disk but the digest differs */
} pc_local_state;

typedef struct {
	char name[160];
	unsigned long long size;
} pc_local_file;

/* Lists .gguf files in the model directory, so the properties pane can show
 * local models even when the catalogue is unavailable. Returns the count. */
int pc_model_local_files(pc_local_file *out, int max_entries);

/* `sha256` may be NULL/empty for files without LFS metadata, in which case an
 * existing file counts as present without verification. */
pc_local_state pc_model_local_state(const char *filename, const char *sha256);

/* Presence only: no hashing. For listing many models in the properties pane. */
pc_local_state pc_model_local_brief(const char *filename);
unsigned long long pc_model_partial_size(const char *filename);
