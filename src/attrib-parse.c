/*
 * attrib-parse.c - a small, tolerant reader for the VAD and diarization
 * documents parakeet.cpp emits.
 *
 * The documents are flat arrays of shallow objects, so this walks objects and
 * reads fields inside each one instead of building a general JSON tree.
 */

#include "attrib-parse.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *skip_string(const char *p)
{
	/* p points at the opening quote */
	++p;
	while (*p && *p != '"') {
		if (*p == '\\' && p[1])
			++p;
		++p;
	}
	return *p == '"' ? p + 1 : p;
}

/* Advances to the next top-level object inside the array at `p`. Returns the
 * position after it, or NULL when there is no further object. */
static const char *next_object(const char *p, const char **start, const char **end)
{
	int depth = 0;

	while (*p && *p != '{' && *p != ']')
		++p;
	if (*p != '{')
		return NULL;

	*start = p;
	for (; *p; ++p) {
		if (*p == '"') {
			p = skip_string(p) - 1;
			continue;
		}
		if (*p == '{') {
			++depth;
		} else if (*p == '}') {
			if (--depth == 0) {
				*end = p;
				return p + 1;
			}
		}
	}
	return NULL; /* unterminated object: malformed */
}

/* Finds `"key"` inside [start, end) and returns the position just after the
 * colon, or NULL. */
static const char *field(const char *start, const char *end, const char *key)
{
	char pattern[64];
	size_t key_len;
	const char *p;

	snprintf(pattern, sizeof(pattern), "\"%s\"", key);
	key_len = strlen(pattern);

	for (p = start; p + key_len <= end; ++p) {
		if (memcmp(p, pattern, key_len) == 0) {
			p += key_len;
			while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'))
				++p;
			if (p < end && *p == ':')
				return p + 1;
			return NULL;
		}
	}
	return NULL;
}

static int read_number(const char *start, const char *end, const char *key, double *out)
{
	const char *p = field(start, end, key);

	if (!p)
		return 0;
	*out = strtod(p, NULL);
	return 1;
}

static int read_int(const char *start, const char *end, const char *key, int *out)
{
	double value;

	if (!read_number(start, end, key, &value))
		return 0;
	*out = (int)value;
	return 1;
}

static int read_string(const char *start, const char *end, const char *key, char *out,
		       size_t out_len)
{
	const char *p = field(start, end, key);
	size_t n = 0;

	if (!p)
		return 0;
	while (p < end && (*p == ' ' || *p == '\t'))
		++p;
	if (p >= end || *p != '"')
		return 0;
	++p;
	while (p < end && *p != '"') {
		char c = *p++;
		if (c == '\\' && p < end) {
			char escaped = *p++;
			switch (escaped) {
			case 'n':
			case 't':
			case 'r':
				c = ' ';
				break;
			case 'u':
				/* Skip the four hex digits; not worth decoding. */
				for (int i = 0; i < 4 && p < end; ++i)
					++p;
				c = '?';
				break;
			default:
				c = escaped;
				break;
			}
		}
		if (n + 1 < out_len)
			out[n++] = c;
	}
	if (out_len)
		out[n] = '\0';
	return 1;
}

static const char *find_array(const char *json, const char *key, int *unterminated)
{
	char pattern[64];
	const char *p;

	snprintf(pattern, sizeof(pattern), "\"%s\"", key);
	p = strstr(json, pattern);
	if (!p)
		return NULL;
	p = strchr(p, '[');
	if (!p)
		return NULL;

	/* The closing bracket must exist, else the document is truncated. */
	{
		int depth = 0;
		const char *q;

		for (q = p; *q; ++q) {
			if (*q == '"') {
				q = skip_string(q) - 1;
				continue;
			}
			if (*q == '[')
				++depth;
			else if (*q == ']' && --depth == 0)
				return p + 1;
		}
	}
	*unterminated = 1;
	return NULL;
}

int pc_vad_parse(const char *json, pc_vad_event *out, int max_events, double *frame_sec)
{
	const char *p, *obj_start, *obj_end;
	int count = 0, unterminated = 0;
	double frame = 0.0;

	if (frame_sec)
		*frame_sec = 0.0;
	if (!json || !out || max_events <= 0)
		return -1;

	read_number(json, json + strlen(json), "frame_sec", &frame);
	if (frame_sec)
		*frame_sec = frame;

	p = find_array(json, "events", &unterminated);
	if (!p)
		return unterminated ? -1 : 0;

	while ((p = next_object(p, &obj_start, &obj_end)) != NULL) {
		char type[16];
		double time = 0.0;
		int frame_index = -1;

		if (count >= max_events)
			return -1;

		if (!read_string(obj_start, obj_end, "type", type, sizeof(type)))
			continue;

		read_number(obj_start, obj_end, "time", &time);
		read_int(obj_start, obj_end, "frame", &frame_index);

		out[count].time = time;
		out[count].frame = frame_index;
		out[count].type = strcmp(type, "end") == 0    ? PC_VAD_END
				  : strcmp(type, "start") == 0 ? PC_VAD_START
							       : 0;
		if (out[count].type == 0)
			continue;
		++count;
	}

	return count;
}

int pc_utt_parse(const char *json, pc_utterance *out, int max_utterances, int *speakers)
{
	const char *p, *obj_start, *obj_end;
	int count = 0, unterminated = 0;
	double value;

	if (speakers)
		*speakers = -1;
	if (!json || !out || max_utterances <= 0)
		return -1;

	if (read_number(json, json + strlen(json), "speakers", &value) && speakers)
		*speakers = (int)value;

	p = find_array(json, "utterances", &unterminated);
	if (!p)
		return unterminated ? -1 : 0;

	while ((p = next_object(p, &obj_start, &obj_end)) != NULL) {
		pc_utterance *u;

		if (count >= max_utterances)
			return -1;

		u = &out[count];
		memset(u, 0, sizeof(*u));
		u->speaker = -1;
		u->conf = 1.0f;

		read_int(obj_start, obj_end, "speaker", &u->speaker);
		read_string(obj_start, obj_end, "text", u->text, sizeof(u->text));
		read_number(obj_start, obj_end, "start", &u->start);
		read_number(obj_start, obj_end, "end", &u->end);
		if (read_number(obj_start, obj_end, "conf", &value))
			u->conf = (float)value;

		if (!u->text[0] && u->start == 0.0 && u->end == 0.0)
			continue;

		++count;
	}

	return count;
}
