/*
 * model-download.c - resumable, verified model transfer over WinHTTP.
 *
 * The transfer runs on its own thread so captions keep working, keeps a .part
 * file so a cancelled or interrupted download resumes, hashes as it writes and
 * compares the result with the digest published by Hugging Face. A mismatch is
 * quarantined (.bad) rather than silently used.
 */

#include "model-download.h"

#include <windows.h>
#include <shlobj.h>
#include <winhttp.h>

#include <stdarg.h>
#include <stdio.h>
#include <wchar.h>
#include <stdlib.h>
#include <string.h>

#include "model-store.h"
#include "sha256.h"

struct pc_download {
	char url[1024];
	char filename[160];
	char dest[600];
	char part[616];
	char sha256[65];
	unsigned long long expected; /* 0 when unknown */

	HANDLE thread;
	CRITICAL_SECTION lock;
	pc_dl_state state;
	char message[512];
	volatile LONG cancel;
	volatile LONG64 done; /* bytes on disk, including a resumed prefix */
	volatile LONG64 total;
};

static void set_message(pc_download *dl, const char *fmt, ...)
{
	va_list args;

	EnterCriticalSection(&dl->lock);
	va_start(args, fmt);
	vsnprintf(dl->message, sizeof(dl->message), fmt, args);
	va_end(args);
	LeaveCriticalSection(&dl->lock);
}

static void set_state(pc_download *dl, pc_dl_state state)
{
	EnterCriticalSection(&dl->lock);
	dl->state = state;
	LeaveCriticalSection(&dl->lock);
}

static void make_dir_for(const char *path)
{
	char dir[600];
	char *slash;

	snprintf(dir, sizeof(dir), "%s", path);
	slash = strrchr(dir, '\\');
	if (!slash)
		return;
	*slash = '\0';

	/* SHCreateDirectoryEx creates intermediate components. */
	SHCreateDirectoryExA(NULL, dir, NULL);
}

/* Reads any partial file into `ctx` and reports its size. Returns nonzero on
 * success (including "no file yet"), zero if the file cannot be read. */
static int hash_existing(pc_download *dl, unsigned long long *size, pc_sha256 *ctx)
{
	FILE *fp = fopen(dl->part, "rb");
	unsigned char *buf;
	size_t got;
	int ok = 1;

	*size = 0;
	pc_sha256_init(ctx);
	if (!fp)
		return 1; /* nothing to resume */

	buf = malloc(256 * 1024);
	if (!buf) {
		fclose(fp);
		return 0;
	}

	while ((got = fread(buf, 1, 256 * 1024, fp)) > 0) {
		pc_sha256_update(ctx, buf, got);
		*size += got;
	}
	if (ferror(fp))
		ok = 0;
	free(buf);
	fclose(fp);
	return ok;
}

static DWORD WINAPI download_thread(LPVOID param)
{
	pc_download *dl = param;
	HINTERNET session = NULL, connect = NULL, request = NULL;
	wchar_t wurl[1024];
	wchar_t host[256];
	wchar_t object[768];
	URL_COMPONENTS parts;
	FILE *fp = NULL;
	pc_sha256 ctx;
	unsigned long long existing = 0;
	DWORD status = 0, status_len = sizeof(status);
	unsigned char *buf = NULL;
	DWORD read = 0;
	int rc = 0;

	memset(&parts, 0, sizeof(parts));
	parts.dwStructSize = sizeof(parts);
	parts.lpszHostName = host;
	parts.dwHostNameLength = (DWORD)(sizeof(host) / sizeof(host[0]));
	parts.lpszUrlPath = object;
	parts.dwUrlPathLength = (DWORD)(sizeof(object) / sizeof(object[0]));

	if (!MultiByteToWideChar(CP_UTF8, 0, dl->url, -1, wurl,
				 (int)(sizeof(wurl) / sizeof(wurl[0])))) {
		set_message(dl, "invalid download URL");
		set_state(dl, PC_DL_FAILED);
		return 1;
	}
	if (!WinHttpCrackUrl(wurl, 0, 0, &parts)) {
		set_message(dl, "could not parse download URL");
		set_state(dl, PC_DL_FAILED);
		return 1;
	}

	make_dir_for(dl->dest);

	/* Never replace an existing model file. The models folder may be a link to
	 * the user's canonical model store, so an existing file is theirs: refuse and
	 * report rather than overwrite it. The UI already skips a file whose digest
	 * matches, so reaching this means a different file shares the name. */
	if (GetFileAttributesA(dl->dest) != INVALID_FILE_ATTRIBUTES) {
		set_message(dl,
			    "a file already exists at %s; move or delete it before downloading",
			    dl->dest);
		set_state(dl, PC_DL_FAILED);
		return 1;
	}

	/* Hash whatever is already on disk so the digest stays a single stream. */
	if (!hash_existing(dl, &existing, &ctx)) {
		set_message(dl, "could not read the partial file");
		set_state(dl, PC_DL_FAILED);
		return 1;
	}
	InterlockedExchange64(&dl->done, (LONG64)existing);

	if (existing > 0)
		set_message(dl, "resuming at %llu bytes", existing);

	fp = fopen(dl->part, existing > 0 ? "ab" : "wb");
	if (!fp) {
		set_message(dl, "could not open %s for writing", dl->part);
		set_state(dl, PC_DL_FAILED);
		return 1;
	}

	session = WinHttpOpen(L"obs-parakeet-captions/0.1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
			      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	if (!session) {
		set_message(dl, "WinHttpOpen failed (%lu)", GetLastError());
		rc = 1;
		goto done;
	}
	WinHttpSetTimeouts(session, 10000, 10000, 20000, 30000);

	connect = WinHttpConnect(session, host, parts.nPort, 0);
	if (!connect) {
		set_message(dl, "WinHttpConnect failed (%lu)", GetLastError());
		rc = 1;
		goto done;
	}

	request = WinHttpOpenRequest(connect, L"GET", object, NULL, WINHTTP_NO_REFERER,
				     WINHTTP_DEFAULT_ACCEPT_TYPES,
				     parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE
									    : 0);
	if (!request) {
		set_message(dl, "WinHttpOpenRequest failed (%lu)", GetLastError());
		rc = 1;
		goto done;
	}

	if (existing > 0) {
		wchar_t range[64];
		swprintf(range, 64, L"Range: bytes=%llu-", existing);
		if (!WinHttpAddRequestHeaders(request, range, (DWORD)-1L,
					      WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE)) {
			set_message(dl, "could not add the Range header (%lu)", GetLastError());
			rc = 1;
			goto done;
		}
	}

	if (!WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
				WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
	    !WinHttpReceiveResponse(request, NULL)) {
		set_message(dl, "download request failed (%lu); partial file kept",
			    GetLastError());
		rc = 1;
		goto done;
	}

	WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
			    WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_len,
			    WINHTTP_NO_HEADER_INDEX);

	if (status == 200 && existing > 0) {
		/* The server ignored Range: restart cleanly rather than corrupting. */
		existing = 0;
		fclose(fp);
		fp = fopen(dl->part, "wb");
		if (!fp) {
			set_message(dl, "could not restart the partial file");
			rc = 1;
			goto done;
		}
		pc_sha256_init(&ctx);
		InterlockedExchange64(&dl->done, 0);
	} else if (status == 416 && existing > 0) {
		/* The server considers the partial file already complete; verification
		 * below decides whether that is true. */
		if (dl->expected > 0 && existing != dl->expected) {
			set_message(dl,
				    "server rejected the resume; the partial file is %llu of %llu bytes",
				    existing, dl->expected);
			rc = 1;
			goto done;
		}
	} else if (status != 200 && status != 206) {
		set_message(dl, "download returned HTTP %lu", status);
		rc = 1;
		goto done;
	}

	{
		wchar_t length[64];
		DWORD length_len = sizeof(length);
		if (WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
					length, &length_len, WINHTTP_NO_HEADER_INDEX)) {
			unsigned long long content = _wcstoui64(length, NULL, 10);
			if (content > 0 && dl->expected == 0)
				InterlockedExchange64(&dl->total, (LONG64)(existing + content));
		}
	}

	buf = malloc(64 * 1024);
	if (!buf) {
		set_message(dl, "out of memory");
		rc = 1;
		goto done;
	}

	for (;;) {
		if (InterlockedCompareExchange(&dl->cancel, 0, 0)) {
			set_state(dl, PC_DL_CANCELLED);
			set_message(dl, "cancelled at %llu bytes; partial file kept",
				    (unsigned long long)InterlockedCompareExchange64(&dl->done, 0, 0));
			rc = 0;
			goto done;
		}

		if (!WinHttpReadData(request, buf, 64 * 1024, &read)) {
			set_message(dl, "download read failed (%lu); partial file kept",
				    GetLastError());
			rc = 1;
			goto done;
		}
		if (read == 0)
			break;

		if (fwrite(buf, 1, read, fp) != read) {
			set_message(dl, "could not write to the partial file");
			rc = 1;
			goto done;
		}

		pc_sha256_update(&ctx, buf, read);
		InterlockedExchangeAdd64(&dl->done, (LONG64)read);
	}

	if (fflush(fp) != 0) {
		set_message(dl, "could not flush the downloaded file");
		rc = 1;
		goto done;
	}
	fclose(fp);
	fp = NULL;

	{
		unsigned long long have = (unsigned long long)InterlockedCompareExchange64(
			&dl->done, 0, 0);
		if (dl->expected > 0 && have != dl->expected) {
			char bad[640];
			snprintf(bad, sizeof(bad), "%s.bad", dl->dest);
			DeleteFileA(bad);
			MoveFileA(dl->part, bad);
			set_message(dl, "size mismatch: got %llu of %llu bytes; quarantined as %s",
				    have, dl->expected, bad);
			set_state(dl, PC_DL_FAILED);
			rc = 2;
			goto done;
		}
	}

	if (dl->sha256[0]) {
		char hex[65];
		pc_sha256_final(&ctx, hex, sizeof(hex));
		if (_stricmp(hex, dl->sha256) != 0) {
			char bad[640];
			snprintf(bad, sizeof(bad), "%s.bad", dl->dest);
			DeleteFileA(bad);
			MoveFileA(dl->part, bad);
			set_message(dl, "digest mismatch (%s); file quarantined as %s", hex, bad);
			set_state(dl, PC_DL_FAILED);
			rc = 2;
			goto done;
		}
	}

	if (!MoveFileExA(dl->part, dl->dest, 0)) {
		set_message(dl, "could not move the download into place (%lu)", GetLastError());
		rc = 1;
		goto done;
	}

	set_message(dl, "downloaded %llu bytes", (unsigned long long)InterlockedCompareExchange64(
							 &dl->done, 0, 0));
	set_state(dl, PC_DL_DONE);
	rc = 0;

done:
	if (fp)
		fclose(fp);
	free(buf);
	if (request)
		WinHttpCloseHandle(request);
	if (connect)
		WinHttpCloseHandle(connect);
	if (session)
		WinHttpCloseHandle(session);

	if (rc == 2) {
		/* Quarantined: nothing to resume. */
	} else if (rc != 0 && InterlockedCompareExchange(&dl->cancel, 0, 0) == 0 &&
		   pc_download_state(dl) == PC_DL_RUNNING) {
		set_state(dl, PC_DL_FAILED);
	}
	return 0;
}

pc_download *pc_download_start(const char *url, const char *filename, const char *sha256,
			       unsigned long long total_bytes, char *err, size_t err_len)
{
	pc_download *dl;

	if (!url || !*url || !filename || !*filename) {
		if (err && err_len)
			snprintf(err, err_len, "missing URL or file name");
		return NULL;
	}

	dl = calloc(1, sizeof(*dl));
	if (!dl) {
		if (err && err_len)
			snprintf(err, err_len, "out of memory");
		return NULL;
	}

	snprintf(dl->url, sizeof(dl->url), "%s", url);
	snprintf(dl->filename, sizeof(dl->filename), "%s", filename);
	if (pc_model_path(filename, dl->dest, sizeof(dl->dest)) != 0) {
		free(dl);
		if (err && err_len)
			snprintf(err, err_len, "invalid model directory");
		return NULL;
	}
	snprintf(dl->part, sizeof(dl->part), "%s.part", dl->dest);
	if (sha256)
		snprintf(dl->sha256, sizeof(dl->sha256), "%s", sha256);
	dl->expected = total_bytes;

	InitializeCriticalSection(&dl->lock);
	dl->state = PC_DL_RUNNING;
	InterlockedExchange64(&dl->total, (LONG64)total_bytes);
	snprintf(dl->message, sizeof(dl->message), "starting");

	dl->thread = CreateThread(NULL, 0, download_thread, dl, 0, NULL);
	if (!dl->thread) {
		if (err && err_len)
			snprintf(err, err_len, "could not create the download thread (%lu)",
				 GetLastError());
		DeleteCriticalSection(&dl->lock);
		free(dl);
		return NULL;
	}
	return dl;
}

void pc_download_cancel(pc_download *dl)
{
	if (dl)
		InterlockedExchange(&dl->cancel, 1);
}

const char *pc_download_filename(const pc_download *dl)
{
	return dl ? dl->filename : "";
}

pc_dl_state pc_download_state(const pc_download *dl)
{
	pc_dl_state state;

	if (!dl)
		return PC_DL_FAILED;
	EnterCriticalSection((CRITICAL_SECTION *)&dl->lock);
	state = dl->state;
	LeaveCriticalSection((CRITICAL_SECTION *)&dl->lock);
	return state;
}

unsigned long long pc_download_bytes(const pc_download *dl)
{
	return dl ? (unsigned long long)InterlockedCompareExchange64(
			    (volatile LONG64 *)&dl->done, 0, 0)
		  : 0;
}

unsigned long long pc_download_total(const pc_download *dl)
{
	return dl ? (unsigned long long)InterlockedCompareExchange64(
			    (volatile LONG64 *)&dl->total, 0, 0)
		  : 0;
}

void pc_download_message(const pc_download *dl, char *out, size_t len)
{
	if (!dl || !out || !len)
		return;
	EnterCriticalSection((CRITICAL_SECTION *)&dl->lock);
	snprintf(out, len, "%s", dl->message);
	LeaveCriticalSection((CRITICAL_SECTION *)&dl->lock);
}

void pc_download_join(pc_download *dl)
{
	if (dl && dl->thread)
		WaitForSingleObject(dl->thread, INFINITE);
}

void pc_download_free(pc_download *dl)
{
	if (!dl)
		return;
	pc_download_cancel(dl);
	if (dl->thread) {
		WaitForSingleObject(dl->thread, 5000);
		CloseHandle(dl->thread);
	}
	DeleteCriticalSection(&dl->lock);
	free(dl);
}
