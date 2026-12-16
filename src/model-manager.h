#pragma once

#include "model-catalog.h"
#include "model-download.h"

/* Process-wide model catalogue and the single active download. The catalogue
 * is fetched on a background thread at module load and on demand; the
 * properties pane reads it synchronously. */

void pc_models_init(void);
void pc_models_shutdown(void);

/* Starts a fetch unless one is running. Returns 1 when loading. */
int pc_models_refresh(void);
int pc_models_is_loading(void);
int pc_models_count(void);
/* Valid until the next refresh completes. */
const pc_model_entry *pc_models_entry(int index);
const char *pc_models_error(void);
/* Copies the model list under the manager lock, for callers on the UI thread. */
int pc_models_snapshot(pc_model_entry *out, int max_entries);
int pc_models_error_copy(char *out, size_t len);

/* The active download, or NULL. Finishing a job does not free it, so the UI can
 * still read the result; starting another replaces and frees the finished one. */
pc_download *pc_models_active(void);
pc_download *pc_models_download(const char *filename, const char *sha256,
				unsigned long long total_bytes, char *err, size_t err_len);
void pc_models_cancel(void);
