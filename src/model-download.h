#pragma once

#include <stddef.h>

typedef enum {
	PC_DL_RUNNING = 0,
	PC_DL_DONE,
	PC_DL_FAILED,
	PC_DL_CANCELLED,
} pc_dl_state;

/* Opaque download job. Runs on its own thread; all getters are safe to call
 * from the UI thread while it runs. */
typedef struct pc_download pc_download;

/* Starts downloading `url` to <models dir>\<filename>. If a partial file
 * exists, the transfer resumes with a Range request. `sha256` may be empty for
 * files without LFS metadata; `total_bytes` may be 0 when unknown. `err` is
 * filled when the job cannot even start (returns NULL). */
pc_download *pc_download_start(const char *url, const char *filename, const char *sha256,
			       unsigned long long total_bytes, char *err, size_t err_len);

void pc_download_cancel(pc_download *dl);
/* File name the job is downloading (borrowed, never NULL). */
const char *pc_download_filename(const pc_download *dl);
pc_dl_state pc_download_state(const pc_download *dl);
unsigned long long pc_download_bytes(const pc_download *dl);
unsigned long long pc_download_total(const pc_download *dl);
void pc_download_message(const pc_download *dl, char *out, size_t len);

/* Waits for the thread to finish (tests and shutdown). */
void pc_download_join(pc_download *dl);
void pc_download_free(pc_download *dl);
