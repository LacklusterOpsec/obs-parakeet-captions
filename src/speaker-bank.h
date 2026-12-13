#pragma once

#include <stddef.h>

/* A session bank of speaker identities: named centroids of speaker embeddings.
 *
 * The library returns L2-normalised embeddings, so a dot product is a cosine.
 * Centroids are kept normalised, which makes matching a dot product too. */

#define PC_SPEAKER_MAX 16
#define PC_SPEAKER_DIM_MAX 512
#define PC_SPEAKER_NAME_LEN 64
#define PC_SPEAKER_SAMPLE_CAP 16 /* centroid weighting stops growing here */

typedef struct {
	char name[PC_SPEAKER_NAME_LEN];
	float centroid[PC_SPEAKER_DIM_MAX];
	int dim;
	int samples;
	float last_score;
} pc_speaker_entry;

typedef struct {
	pc_speaker_entry entries[PC_SPEAKER_MAX];
	int count;
	int dim;
	char family[160];
	char identity[96];
} pc_speaker_bank;

void pc_bank_init(pc_speaker_bank *bank);
void pc_bank_clear(pc_speaker_bank *bank);

/* Best matching entry and its score; -1 when the bank is empty or `emb` has the
 * wrong dimension. `score` may be NULL. */
int pc_bank_match(const pc_speaker_bank *bank, const float *emb, int dim, float *score);

/* Adds a voice under `name` (NULL -> "Speaker N"). Returns the new index, or -1
 * when the bank is full. */
int pc_bank_enroll(pc_speaker_bank *bank, const float *emb, int dim, const char *name);

/* Identify-or-enroll: returns the entry index, sets `score` and `created`.
 * Below the threshold a new entry is created; at the cap the best match is
 * returned instead of growing the bank. -1 on invalid input. */
int pc_bank_identify(pc_speaker_bank *bank, const float *emb, int dim, float threshold,
		     float *score, int *created);

/* Rename / merge (the naming change builds on these). */
int pc_bank_rename(pc_speaker_bank *bank, int index, const char *name);
int pc_bank_merge(pc_speaker_bank *bank, int source, int target);

/* JSON persistence tagged with the encoder fingerprint.
 * Load returns 0 when applied, 1 when applied with a warning (same encoder
 * family, different weights), and -1 on error. A different family starts empty
 * and returns 1 with the reason in `err`. */
int pc_bank_save(const pc_speaker_bank *bank, const char *path);
int pc_bank_load(pc_speaker_bank *bank, const char *path, const char *family,
		 const char *identity, char *err, size_t err_len);
