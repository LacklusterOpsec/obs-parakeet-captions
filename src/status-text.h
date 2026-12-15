#pragma once

#include "model-download.h"

#include <stddef.h>

/* Presentation strings for the Status block, kept free of OBS so they can be
 * unit-tested. Each row carries its label ("Download: ...") because OBS info
 * rows have no label/value split. */

typedef enum {
	PC_SEV_NORMAL = 0,
	PC_SEV_WARNING,
	PC_SEV_ERROR,
} pc_severity;

/* "Download: Idle" / "Running - 12.3 / 103.6 MB (12%)" / "Done - ..." /
 * "Cancelled - ... kept (resumable)" / "Failed - <message>". A failure is the
 * only state that returns PC_SEV_ERROR. */
pc_severity pc_status_download(char *out, size_t len, int have_download, pc_dl_state state,
			       unsigned long long done, unsigned long long total,
			       const char *message);

/* "Capture: ● Active (<source>)" or "Capture: ○ Inactive". */
void pc_status_capture(char *out, size_t len, int active, const char *source);
