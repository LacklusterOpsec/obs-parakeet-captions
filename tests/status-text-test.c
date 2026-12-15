/*
 * status-text-test.c - the Status rows and their severity.
 */

#include <stdio.h>
#include <string.h>

#include "status-text.h"

static int failures;

static void check(const char *label, int ok)
{
	if (ok) {
		printf("ok   %s\n", label);
	} else {
		printf("FAIL %s\n", label);
		failures++;
	}
}

int main(void)
{
	char buf[256];
	pc_severity sev;

	sev = pc_status_download(buf, sizeof(buf), 0, PC_DL_RUNNING, 0, 0, "");
	check("idle text", strcmp(buf, "Download: Idle") == 0);
	check("idle is normal, not warning", sev == PC_SEV_NORMAL);

	sev = pc_status_download(buf, sizeof(buf), 1, PC_DL_RUNNING, 12 * 1048576ULL,
				 104 * 1048576ULL, "");
	check("running shows MB and %", strstr(buf, "Running") && strstr(buf, "12.0 / 104.0 MB") &&
						strstr(buf, "(12%)"));
	check("running is normal", sev == PC_SEV_NORMAL);

	sev = pc_status_download(buf, sizeof(buf), 1, PC_DL_DONE, 104 * 1048576ULL,
				 104 * 1048576ULL, "");
	check("done text", strstr(buf, "Done - 104.0 MB") != NULL);
	check("done is normal", sev == PC_SEV_NORMAL);

	sev = pc_status_download(buf, sizeof(buf), 1, PC_DL_CANCELLED, 60 * 1048576ULL,
				 1309 * 1048576ULL, "cancelled by user");
	check("cancelled is resumable", strstr(buf, "Cancelled") && strstr(buf, "resumable"));
	check("cancelled is normal", sev == PC_SEV_NORMAL);

	sev = pc_status_download(buf, sizeof(buf), 1, PC_DL_FAILED, 0, 0, "digest mismatch");
	check("failed includes reason", strstr(buf, "Failed - digest mismatch") != NULL);
	check("failed is error", sev == PC_SEV_ERROR);

	pc_status_capture(buf, sizeof(buf), 1, "WinMic");
	check("capture active", strstr(buf, "Capture:") && strstr(buf, "Active (WinMic)"));
	pc_status_capture(buf, sizeof(buf), 0, NULL);
	check("capture inactive", strstr(buf, "Inactive") != NULL);

	printf("%s\n", failures ? "status-text: FAILED" : "status-text: all checks passed");
	return failures ? 1 : 0;
}
