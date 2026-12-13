#pragma once

#include <stddef.h>

/* One downloadable model file from the published repository. */
typedef struct {
	char path[128];
	unsigned long long size;
	char sha256[65]; /* empty when the file is not stored as LFS */
} pc_model_entry;

/* Fetches the Hugging Face tree for mudler/parakeet-cpp-gguf and fills `out`
 * with its .gguf files (models only). Returns the entry count, or -1 on failure
 * with a reason in `err`. Network-bound: call from a worker, never the UI. */
int pc_catalog_fetch(pc_model_entry *out, int max_entries, char *err, size_t err_len);

/* Download URL for one catalogue entry ("resolve/main", follows redirects). */
void pc_catalog_url(const char *path, char *out, size_t len);
