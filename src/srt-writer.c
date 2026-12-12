#include "srt-writer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct cue {
	double start;
	double end;
	char *text;
};

struct pc_srt {
	char path[512];
	double offset;
	struct cue *cues;
	size_t count;
	size_t capacity;
};

static void format_time(double seconds, char *out, size_t out_len)
{
	long long total_ms;
	long long hours, minutes, secs, millis;

	if (seconds < 0.0)
		seconds = 0.0;

	total_ms = (long long)(seconds * 1000.0 + 0.5);
	hours = total_ms / 3600000;
	total_ms %= 3600000;
	minutes = total_ms / 60000;
	total_ms %= 60000;
	secs = total_ms / 1000;
	millis = total_ms % 1000;

	snprintf(out, out_len, "%02lld:%02lld:%02lld,%03lld", hours, minutes, secs, millis);
}

static void rewrite(pc_srt *srt)
{
	FILE *f;
	size_t i;
	char start[32], end[32];

	f = fopen(srt->path, "wb");
	if (!f)
		return;

	for (i = 0; i < srt->count; ++i) {
		format_time(srt->cues[i].start, start, sizeof(start));
		format_time(srt->cues[i].end, end, sizeof(end));
		fprintf(f, "%zu\r\n%s --> %s\r\n%s\r\n\r\n", i + 1, start, end, srt->cues[i].text);
	}
	fclose(f);
}

pc_srt *pc_srt_open(const char *path, double offset_s)
{
	pc_srt *srt;

	if (!path || !*path)
		return NULL;

	srt = calloc(1, sizeof(*srt));
	if (!srt)
		return NULL;

	snprintf(srt->path, sizeof(srt->path), "%s", path);
	srt->offset = offset_s;
	rewrite(srt); /* create the file immediately */
	return srt;
}

void pc_srt_add(pc_srt *srt, double start_s, double end_s, const char *text)
{
	struct cue *cue;

	if (!srt || !text || !*text)
		return;

	if (srt->count == srt->capacity) {
		size_t next = srt->capacity ? srt->capacity * 2 : 64;
		struct cue *grown = realloc(srt->cues, next * sizeof(*grown));
		if (!grown)
			return;
		srt->cues = grown;
		srt->capacity = next;
	}

	if (end_s <= start_s)
		end_s = start_s + 0.5;

	cue = &srt->cues[srt->count];
	cue->start = start_s + srt->offset;
	cue->end = end_s + srt->offset;
	cue->text = _strdup(text);
	if (!cue->text)
		return;

	srt->count++;
	rewrite(srt);
}

void pc_srt_close(pc_srt *srt)
{
	size_t i;

	if (!srt)
		return;

	for (i = 0; i < srt->count; ++i)
		free(srt->cues[i].text);
	free(srt->cues);
	free(srt);
}

int pc_srt_count(const pc_srt *srt)
{
	return srt ? (int)srt->count : 0;
}
