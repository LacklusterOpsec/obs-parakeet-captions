/*
 * downloader-test.c - drive one model transfer from the command line.
 *
 *   downloader-test <url> <filename> <sha256|-> <total-bytes|0> [cancel-after-ms]
 *
 * Uses PC_MODELS_DIR for the destination, so a harness can point it at scratch
 * space. Prints progress and exits 0 when the job finishes (done or cancelled);
 * the harness then inspects the files on disk.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "model-download.h"

int main(int argc, char **argv)
{
	pc_download *dl;
	char err[256] = {0};
	unsigned long long total = 0;
	DWORD started, cancel_after = 0;
	const char *sha;
	int cancelled = 0;

	if (argc < 5) {
		printf("usage: %s <url> <filename> <sha256|-> <total> [cancel-after-ms]\n",
		       argv[0]);
		return 2;
	}

	sha = strcmp(argv[3], "-") == 0 ? "" : argv[3];
	total = _strtoui64(argv[4], NULL, 10);
	if (argc > 5)
		cancel_after = (DWORD)atoi(argv[5]);

	dl = pc_download_start(argv[1], argv[2], sha, total, err, sizeof(err));
	if (!dl) {
		printf("FAIL: could not start: %s\n", err);
		return 1;
	}

	started = GetTickCount();
	while (pc_download_state(dl) == PC_DL_RUNNING) {
		DWORD elapsed = GetTickCount() - started;
		char msg[512];
		unsigned long long done = pc_download_bytes(dl);
		unsigned long long all = pc_download_total(dl);

		pc_download_message(dl, msg, sizeof(msg));
		printf("\r%llu/%llu (%.1f%%) %s", done, all,
		       all ? 100.0 * (double)done / (double)all : 0.0, msg);
		fflush(stdout);

		if (cancel_after && elapsed >= cancel_after && !cancelled) {
			printf("\ncancelling at %lu ms\n", elapsed);
			pc_download_cancel(dl);
			cancelled = 1;
		}
		Sleep(200);
	}

	{
		char msg[512];
		pc_download_message(dl, msg, sizeof(msg));
		printf("\nstate=%d bytes=%llu/%llu %s\n", (int)pc_download_state(dl),
		       pc_download_bytes(dl), pc_download_total(dl), msg);
	}

	pc_download_join(dl);
	pc_download_free(dl);
	return 0;
}
