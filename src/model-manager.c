/*
 * model-manager.c - the cached catalogue and the one active download.
 *
 * The catalogue fetch is network-bound, so it runs on its own thread and the
 * properties pane only ever reads a cached snapshot. Downloads likewise run on
 * a worker; this module just keeps the handle for the UI.
 */

#include "model-manager.h"

#include <windows.h>

#include <stdio.h>
#include <string.h>

#define MAX_MODELS 256

static CRITICAL_SECTION lock;
static int inited;

static pc_model_entry models[MAX_MODELS];
static int model_count;
static char catalog_error[256];
static int loading;

static HANDLE fetch_thread;
static int stopping;

static pc_download *active;

static DWORD WINAPI fetch_main(LPVOID unused)
{
	pc_model_entry local[MAX_MODELS];
	char err[256] = {0};
	int count;

	(void)unused;

	count = pc_catalog_fetch(local, MAX_MODELS, err, sizeof(err));

	EnterCriticalSection(&lock);
	if (count > 0) {
		memcpy(models, local, sizeof(local));
		model_count = count;
		catalog_error[0] = '\0';
	} else {
		/* Keep any previously fetched list; only report the failure. */
		snprintf(catalog_error, sizeof(catalog_error), "%s",
			 err[0] ? err : "catalogue unavailable");
	}
	loading = 0;
	LeaveCriticalSection(&lock);
	return 0;
}

void pc_models_init(void)
{
	if (inited)
		return;
	InitializeCriticalSection(&lock);
	inited = 1;
	catalog_error[0] = '\0';
	pc_models_refresh();
}

void pc_models_shutdown(void)
{
	if (!inited)
		return;

	EnterCriticalSection(&lock);
	stopping = 1;
	LeaveCriticalSection(&lock);

	pc_models_cancel();
	if (active) {
		pc_download_free(active);
		active = NULL;
	}

	if (fetch_thread) {
		WaitForSingleObject(fetch_thread, 15000);
		CloseHandle(fetch_thread);
		fetch_thread = NULL;
	}

	DeleteCriticalSection(&lock);
	inited = 0;
}

static DWORD WINAPI fetch_main(LPVOID unused);

static DWORD WINAPI fetch_main(LPVOID unused);

int pc_models_refresh(void)
{
	EnterCriticalSection(&lock);
	if (loading || stopping) {
		int busy = loading;
		LeaveCriticalSection(&lock);
		return busy;
	}
	loading = 1;
	LeaveCriticalSection(&lock);

	if (fetch_thread) {
		CloseHandle(fetch_thread);
		fetch_thread = NULL;
	}
	fetch_thread = CreateThread(NULL, 0, fetch_main, NULL, 0, NULL);
	if (!fetch_thread) {
		EnterCriticalSection(&lock);
		loading = 0;
		snprintf(catalog_error, sizeof(catalog_error),
			 "could not start the catalogue thread");
		LeaveCriticalSection(&lock);
		return 0;
	}
	return 1;
}

int pc_models_is_loading(void)
{
	int value;

	if (!inited)
		return 0;
	EnterCriticalSection(&lock);
	value = loading;
	LeaveCriticalSection(&lock);
	return value;
}

int pc_models_count(void)
{
	int value;

	if (!inited)
		return 0;
	EnterCriticalSection(&lock);
	value = model_count;
	LeaveCriticalSection(&lock);
	return value;
}

const pc_model_entry *pc_models_entry(int index)
{
	const pc_model_entry *entry = NULL;

	if (!inited)
		return NULL;
	EnterCriticalSection(&lock);
	if (index >= 0 && index < model_count)
		entry = &models[index];
	LeaveCriticalSection(&lock);
	return entry;
}

int pc_models_snapshot(pc_model_entry *out, int max_entries)
{
	int n = 0;

	if (!inited || !out || max_entries <= 0)
		return 0;
	EnterCriticalSection(&lock);
	if (model_count < max_entries)
		n = model_count;
	else
		n = max_entries;
	if (n > 0)
		memcpy(out, models, (size_t)n * sizeof(*out));
	LeaveCriticalSection(&lock);
	return n;
}

const char *pc_models_error(void)
{
	const char *err;

	if (!inited)
		return "";
	EnterCriticalSection(&lock);
	err = catalog_error;
	LeaveCriticalSection(&lock);
	return err;
}

int pc_models_error_copy(char *out, size_t len)
{
	if (!out || len == 0)
		return 0;
	out[0] = '\0';
	if (!inited)
		return 0;
	EnterCriticalSection(&lock);
	snprintf(out, len, "%s", catalog_error);
	LeaveCriticalSection(&lock);
	return 1;
}

pc_download *pc_models_active(void)
{
	return active;
}

pc_download *pc_models_download(const char *filename, const char *sha256,
				unsigned long long total_bytes, char *err, size_t err_len)
{
	char url[1024];

	if (!inited) {
		if (err && err_len)
			snprintf(err, err_len, "model manager not initialised");
		return NULL;
	}

	if (active) {
		if (pc_download_state(active) == PC_DL_RUNNING) {
			if (err && err_len)
				snprintf(err, err_len, "another download is already running");
			return NULL;
		}
		pc_download_free(active);
		active = NULL;
	}

	pc_catalog_url(filename, url, sizeof(url));
	active = pc_download_start(url, filename, sha256, total_bytes, err, err_len);
	return active;
}

void pc_models_cancel(void)
{
	if (active)
		pc_download_cancel(active);
}
