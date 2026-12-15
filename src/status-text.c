/*
 * status-text.c - the status rows of the properties pane, without OBS.
 * See status-text.h.
 */

#include "status-text.h"

#include <stdio.h>

#define MB 1048576.0

pc_severity pc_status_download(char *out, size_t len, int have_download, pc_dl_state state,
			       unsigned long long done, unsigned long long total,
			       const char *message)
{
	if (!have_download) {
		snprintf(out, len, "Download: Idle");
		return PC_SEV_NORMAL;
	}

	switch (state) {
	case PC_DL_RUNNING:
		snprintf(out, len, "Download: Running - %.1f / %.1f MB (%.0f%%)",
			 (double)done / MB, (double)total / MB,
			 total ? 100.0 * (double)done / (double)total : 0.0);
		return PC_SEV_NORMAL;
	case PC_DL_DONE:
		snprintf(out, len, "Download: Done - %.1f MB", (double)done / MB);
		return PC_SEV_NORMAL;
	case PC_DL_CANCELLED:
		snprintf(out, len, "Download: Cancelled - %.1f MB kept (resumable)",
			 (double)done / MB);
		return PC_SEV_NORMAL;
	case PC_DL_FAILED:
	default:
		snprintf(out, len, "Download: Failed - %s",
			 (message && *message) ? message : "unknown error");
		return PC_SEV_ERROR;
	}
}

void pc_status_capture(char *out, size_t len, int active, const char *source)
{
	if (active)
		snprintf(out, len, "Capture: \xE2\x97\x8F Active (%s)",
			 (source && *source) ? source : "?");
	else
		snprintf(out, len, "Capture: \xE2\x97\x8B Inactive");
}
