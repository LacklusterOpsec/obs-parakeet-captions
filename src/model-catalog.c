/*
 * model-catalog.c - list the models published in mudler/parakeet-cpp-gguf.
 *
 * Uses the Hugging Face tree API, which returns name, size and the LFS SHA-256
 * for every file without downloading anything:
 *
 *   GET https://huggingface.co/api/models/mudler/parakeet-cpp-gguf/tree/main
 *   [{"type":"file","path":"tdt_ctc-110m-q8_0.gguf","size":178...,
 *     "oid":"...","lfs":{"oid":"<sha256>","size":...}}]
 *
 * The parser is deliberately small and forgiving: it walks "path" fields and
 * takes the first "size" after each, plus the 64-hex "oid" inside "lfs".
 */

#include "model-catalog.h"

#include <windows.h>
#include <winhttp.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CATALOG_HOST L"huggingface.co"
#define CATALOG_PATH L"/api/models/mudler/parakeet-cpp-gguf/tree/main"
#define MAX_BODY (4u * 1024u * 1024u)

static void set_err(char *err, size_t len, const char *fmt, ...)
{
	va_list args;

	if (!err || !len)
		return;
	va_start(args, fmt);
	vsnprintf(err, len, fmt, args);
	va_end(args);
}

static char *http_get(const wchar_t *path, size_t *out_len, char *err, size_t err_len)
{
	HINTERNET session, connect, request;
	DWORD status = 0, status_len = sizeof(status);
	char *body = NULL;
	size_t capacity = 64 * 1024, used = 0;
	DWORD read;

	session = WinHttpOpen(L"obs-parakeet-captions/0.1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
			      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	if (!session) {
		set_err(err, err_len, "WinHttpOpen failed (%lu)", GetLastError());
		return NULL;
	}
	WinHttpSetTimeouts(session, 5000, 5000, 10000, 20000);

	connect = WinHttpConnect(session, CATALOG_HOST, INTERNET_DEFAULT_HTTPS_PORT, 0);
	if (!connect) {
		set_err(err, err_len, "WinHttpConnect failed (%lu)", GetLastError());
		WinHttpCloseHandle(session);
		return NULL;
	}

	request = WinHttpOpenRequest(connect, L"GET", path, NULL, WINHTTP_NO_REFERER,
				     WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
	if (!request) {
		set_err(err, err_len, "WinHttpOpenRequest failed (%lu)", GetLastError());
		WinHttpCloseHandle(connect);
		WinHttpCloseHandle(session);
		return NULL;
	}

	if (!WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0,
				0, 0) ||
	    !WinHttpReceiveResponse(request, NULL)) {
		set_err(err, err_len, "catalogue request failed (%lu)", GetLastError());
		goto done;
	}

	WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
			    WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_len,
			    WINHTTP_NO_HEADER_INDEX);
	if (status != 200) {
		set_err(err, err_len, "catalogue returned HTTP %lu", status);
		goto done;
	}

	body = malloc(capacity);
	if (!body) {
		set_err(err, err_len, "out of memory");
		goto done;
	}

	for (;;) {
		if (used + 16 * 1024 > capacity) {
			char *grown;
			if (capacity >= MAX_BODY) {
				set_err(err, err_len, "catalogue response too large");
				free(body);
				body = NULL;
				goto done;
			}
			capacity *= 2;
			grown = realloc(body, capacity);
			if (!grown) {
				set_err(err, err_len, "out of memory");
				free(body);
				body = NULL;
				goto done;
			}
			body = grown;
		}

		if (!WinHttpReadData(request, body + used, (DWORD)(capacity - used), &read)) {
			set_err(err, err_len, "catalogue read failed (%lu)", GetLastError());
			free(body);
			body = NULL;
			goto done;
		}
		if (read == 0)
			break;
		used += read;
	}

	body[used < capacity ? used : capacity - 1] = '\0';
	*out_len = used;

done:
	WinHttpCloseHandle(request);
	WinHttpCloseHandle(connect);
	WinHttpCloseHandle(session);
	return body;
}

static int is_hex(const char *s, size_t len)
{
	size_t i;

	for (i = 0; i < len; ++i) {
		char c = s[i];
		if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
			return 0;
	}
	return 1;
}

/* Finds `key` inside [start, end) and returns the offset just past it. */
static const char *find_in(const char *start, const char *end, const char *key)
{
	size_t key_len = strlen(key);
	const char *p = start;

	while (p && p + key_len <= end) {
		const char *hit = strstr(p, key);
		if (!hit || hit + key_len > end)
			return NULL;
		return hit + key_len;
	}
	return NULL;
}

int pc_catalog_fetch(pc_model_entry *out, int max_entries, char *err, size_t err_len){
	char *body;
	size_t len = 0;
	const char *p;
	int count = 0;

	if (!out || max_entries <= 0) {
		set_err(err, err_len, "invalid output buffer");
		return -1;
	}

	body = http_get(CATALOG_PATH, &len, err, err_len);
	if (!body)
		return -1;

	/* Walk one JSON object at a time. Hugging Face emits "size" before "path",
	 * so fields must be read within their own object rather than by searching
	 * forward from the path. */
	p = body;
	while (count < max_entries) {
		const char *open = strchr(p, '{');
		const char *end = open;
		const char *path_start, *path_end, *size_start, *lfs_start, *oid_start;
		pc_model_entry *entry;
		int depth = 0;
		size_t name_len;

		if (!open)
			break;

		while (*end) {
			if (*end == '{')
				depth++;
			else if (*end == '}' && --depth == 0)
				break;
			end++;
		}
		if (!*end)
			break;

		path_start = find_in(open, end, "\"path\":\"");
		if (!path_start) {
			p = end + 1;
			continue;
		}
		path_end = memchr(path_start, '"', (size_t)(end - path_start));
		if (!path_end) {
			p = end + 1;
			continue;
		}

		name_len = (size_t)(path_end - path_start);
		if (name_len < 5 || name_len >= sizeof(entry->path) ||
		    strncmp(path_end - 5, ".gguf", 5) != 0) {
			p = end + 1;
			continue;
		}

		entry = &out[count];
		memset(entry, 0, sizeof(*entry));
		memcpy(entry->path, path_start, name_len);
		entry->path[name_len] = '\0';

		size_start = find_in(open, end, "\"size\":");
		if (size_start)
			entry->size = _strtoui64(size_start, NULL, 10);

		/* SHA-256 lives inside "lfs"; the top-level "oid" is a git SHA-1. */
		lfs_start = find_in(open, end, "\"lfs\":");
		if (lfs_start) {
			oid_start = find_in(lfs_start, end, "\"oid\":\"");
			if (oid_start && is_hex(oid_start, 64)) {
				memcpy(entry->sha256, oid_start, 64);
				entry->sha256[64] = '\0';
			}
		}

		count++;
		p = end + 1;
	}

	free(body);

	if (count == 0) {
		set_err(err, err_len, "catalogue contained no .gguf files");
		return -1;
	}
	return count;
}

void pc_catalog_url(const char *path, char *out, size_t len)
{
	snprintf(out, len,
		 "https://huggingface.co/mudler/parakeet-cpp-gguf/resolve/main/%s?download=true",
		 path ? path : "");
}
