#include "stream-state.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *skip_ws(const char *p)
{
	while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
		++p;
	return p;
}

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

static const char *find_field(const char *start, const char *end, const char *key)
{
	char pattern[64];
	size_t key_len;
	const char *p;

	snprintf(pattern, sizeof(pattern), "\"%s\"", key);
	key_len = strlen(pattern);
	for (p = start; p + key_len <= end; ++p) {
		if (memcmp(p, pattern, key_len) == 0) {
			p += key_len;
			p = skip_ws(p);
			if (*p == ':')
				return skip_ws(p + 1);
			return NULL;
		}
	}
	return NULL;
}

static int read_json_string(const char **pp, char *out, size_t out_len)
{
	const char *p = *pp;
	size_t n = 0;

	if (*p != '"')
		return -1;
	++p;
	while (*p && *p != '"') {
		char c = *p++;

		if (c == '\\' && *p) {
			char escaped = *p++;

			switch (escaped) {
			case 'n':
			case 't':
			case 'r':
				c = ' ';
				break;
			case 'u':
				for (int i = 0; i < 4 && *p; ++i)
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
	if (*p == '"')
		++p;
	*pp = p;
	return 0;
}

static int read_string_field(const char *start, const char *end, const char *key, char *out,
			     size_t out_len)
{
	const char *p = find_field(start, end, key);

	if (!p)
		return 0;
	return read_json_string(&p, out, out_len) == 0;
}

static int read_number_field(const char *start, const char *end, const char *key, double *out)
{
	const char *p = find_field(start, end, key);

	if (!p)
		return 0;
	*out = strtod(p, NULL);
	return 1;
}

static const char *array_start(const char *json, const char *key)
{
	const char *p = find_field(json, json + strlen(json), key);

	return p && *p == '[' ? p + 1 : NULL;
}

/* Advances to the next object in an array. Returns NULL on malformed/end and
 * sets *unterminated when EOF arrives inside an object. */
static const char *next_object(const char *p, const char **start, const char **end,
			       int *unterminated)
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
	if (unterminated)
		*unterminated = 1;
	return NULL;
}

static void append_text(char *dst, size_t cap, const char *src)
{
	size_t used = strlen(dst);
	size_t add = strlen(src);

	if (used + add >= cap) {
		if (used + 1 < cap)
			add = cap - 1 - used;
		else
			add = 0;
	}
	memcpy(dst + used, src, add);
	dst[used + add] = '\0';
}

static void trim_leading(char *s)
{
	char *p = s;

	while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
		++p;
	if (p != s)
		memmove(s, p, strlen(p) + 1);
}

static void trim_trailing(char *s)
{
	size_t n = strlen(s);

	while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\n' ||
			 s[n - 1] == '\r'))
		s[--n] = '\0';
}

static void join_words(const pc_stream_word *words, int count, char *out, size_t out_len)
{
	size_t used = 0;

	out[0] = '\0';
	for (int i = 0; i < count; ++i) {
		int n = snprintf(out + used, out_len - used, "%s%s", i ? " " : "", words[i].w);

		if (n < 0 || (size_t)n >= out_len - used)
			break;
		used += (size_t)n;
	}
}

static float max_word_end(const pc_stream_state *s)
{
	float end = 0.0f;

	for (int i = 0; i < s->word_count; ++i)
		if (s->words[i].end > end)
			end = s->words[i].end;
	return end;
}

void pc_stream_state_init(pc_stream_state *s, int flushes_on_eou)
{
	if (!s)
		return;
	memset(s, 0, sizeof(*s));
	s->flushes_on_eou = flushes_on_eou ? 1 : 0;
}

int pc_stream_state_feed(pc_stream_state *s, const char *json, double stream_now)
{
	pc_stream_word incoming[64];
	int incoming_count = 0;
	char delta[PC_STREAM_TEXT_MAX];
	char eou_type[16];
	const char *p, *obj_start, *obj_end;
	int unterminated = 0;
	int eou = 0;
	double eou_time = -1.0;

	if (!s || !json)
		return -1;

	/* Top-level text delta and EOU flag/event. */
	delta[0] = '\0';
	if (read_string_field(json, json + strlen(json), "text", delta, sizeof(delta))) {
		if (delta[0]) {
			if (!s->utterance[0] && !s->word_count) {
				s->utterance_start = stream_now;
				s->have_utterance_start = 1;
			}
			append_text(s->utterance, sizeof(s->utterance), delta);
		}
	}

	{
		double flag = 0.0;

		if (read_number_field(json, json + strlen(json), "eou", &flag) && flag != 0.0)
			eou = 1;
	}

	/* Finalized words drained by this feed/finalize. */
	p = array_start(json, "words");
	if (p) {
		while ((p = next_object(p, &obj_start, &obj_end, &unterminated)) != NULL) {
			pc_stream_word w;
			double start = 0.0, end = 0.0;

			memset(&w, 0, sizeof(w));
			if (!read_string_field(obj_start, obj_end, "w", w.w, sizeof(w.w)))
				continue;
			read_number_field(obj_start, obj_end, "start", &start);
			read_number_field(obj_start, obj_end, "end", &end);
			w.start = (float)start;
			w.end = (float)end;
			if (!w.w[0])
				continue;
			if (incoming_count < (int)(sizeof(incoming) / sizeof(incoming[0])))
				incoming[incoming_count++] = w;
		}
		if (unterminated)
			return -1;
	}

	/* Events array: find an EOU event timestamp. */
	p = array_start(json, "events");
	if (p) {
		unterminated = 0;
		while ((p = next_object(p, &obj_start, &obj_end, &unterminated)) != NULL) {
			eou_type[0] = '\0';
			if (!read_string_field(obj_start, obj_end, "type", eou_type,
					       sizeof(eou_type)))
				continue;
			if (strcmp(eou_type, "eou") == 0) {
				double t = 0.0;

				eou = 1;
				if (read_number_field(obj_start, obj_end, "t", &t))
					eou_time = t;
			}
		}
		if (unterminated)
			return -1;
	}

	for (int i = 0; i < incoming_count; ++i) {
		const pc_stream_word *w = &incoming[i];

		/* A late trailing word already covered by the committed text/timing. */
		if (s->have_skip && w->end <= s->skip_until + 0.001f)
			continue;
		if (s->have_skip && w->end > s->skip_until)
			s->have_skip = 0;
		if (s->word_count < PC_STREAM_MAX_WORDS)
			s->words[s->word_count++] = *w;
		if (!s->have_utterance_start) {
			s->utterance_start = w->start;
			s->have_utterance_start = 1;
		}
	}

	if (eou) {
		float word_end = max_word_end(s);

		s->boundary = (float)(eou_time > (double)word_end ? eou_time : (double)word_end);
		if (s->boundary <= 0.0f)
			s->boundary = (float)stream_now;
		s->eou_pending = 1;
	}
	return 0;
}

void pc_stream_state_partial(pc_stream_state *s, char *out, size_t out_len)
{
	if (!s || !out || out_len == 0)
		return;
	if (s->utterance[0]) {
		snprintf(out, out_len, "%s", s->utterance);
	} else if (s->word_count > 0) {
		join_words(s->words, s->word_count, out, out_len);
	} else {
		out[0] = '\0';
	}
	trim_leading(out);
	trim_trailing(out);
}

int pc_stream_state_has_eou(const pc_stream_state *s)
{
	return s && s->eou_pending;
}

static int take_line(pc_stream_state *s, int have_boundary, double boundary, double now,
		     char *line, size_t line_len, double *start, double *end)
{
	char built[PC_STREAM_TEXT_MAX];
	int words_used = 0;
	double start_time = 0.0, end_time = 0.0;

	if (!s || !line || line_len == 0)
		return 0;

	built[0] = '\0';
	if (s->utterance[0]) {
		snprintf(built, sizeof(built), "%s", s->utterance);
	} else if (s->word_count > 0) {
		join_words(s->words, s->word_count, built, sizeof(built));
	}
	trim_leading(built);
	trim_trailing(built);
	if (!built[0])
		return 0;

	if (have_boundary) {
		for (int i = 0; i < s->word_count; ++i) {
			if (s->words[i].end <= (float)boundary + 0.05f)
				words_used++;
			else
				break;
		}
	} else {
		words_used = s->word_count;
	}

	if (words_used > 0) {
		start_time = s->words[0].start;
		end_time = s->words[words_used - 1].end;
	} else {
		start_time = s->have_utterance_start ? s->utterance_start : now;
		end_time = have_boundary ? boundary : now;
	}
	if (have_boundary && end_time < boundary && words_used == s->word_count)
		end_time = boundary;
	if (end_time < start_time)
		end_time = start_time;

	snprintf(line, line_len, "%s", built);
	if (start)
		*start = start_time;
	if (end)
		*end = end_time;

	/* Clear the committed text and words. If a next-utterance word was already
	 * present past the boundary, keep it as the start of the next line. */
	if (words_used < s->word_count) {
		int remain = s->word_count - words_used;

		memmove(&s->words[0], &s->words[words_used],
			(size_t)remain * sizeof(s->words[0]));
		s->word_count = remain;
		s->utterance[0] = '\0';
		join_words(s->words, s->word_count, s->utterance, sizeof(s->utterance));
		s->utterance_start = end_time;
		s->have_utterance_start = 1;
	} else {
		s->word_count = 0;
		s->utterance[0] = '\0';
		s->have_utterance_start = 0;
	}
	if (have_boundary) {
		s->skip_until = (float)boundary;
		s->have_skip = 1;
		s->eou_pending = 0;
		s->boundary = 0.0f;
	}
	return 1;
}

int pc_stream_state_take_eou_line(pc_stream_state *s, char *line, size_t line_len, double *start,
				  double *end)
{
	if (!s || !s->eou_pending)
		return 0;
	if (!take_line(s, 1, s->boundary, s->boundary, line, line_len, start, end)) {
		/* Even an empty EOU clears the pending boundary. */
		s->eou_pending = 0;
		s->boundary = 0.0f;
		return 0;
	}
	return 1;
}

int pc_stream_state_take_max_line(pc_stream_state *s, double stream_now, int max_seconds,
				  char *line, size_t line_len, double *start, double *end)
{
	double begin;

	if (!s || max_seconds <= 0 || (!s->utterance[0] && s->word_count == 0))
		return 0;
	begin = s->word_count > 0 ? s->words[0].start
				  : (s->have_utterance_start ? s->utterance_start : stream_now);
	if (stream_now - begin < (double)max_seconds)
		return 0;
	if (!take_line(s, 0, stream_now, stream_now, line, line_len, start, end))
		return 0;
	s->skip_until = (float)stream_now;
	s->have_skip = 1;
	return 1;
}

int pc_stream_state_take_final_line(pc_stream_state *s, double stream_now, char *line,
				    size_t line_len, double *start, double *end)
{
	if (!s || (!s->utterance[0] && s->word_count == 0))
		return 0;
	return take_line(s, 0, stream_now, stream_now, line, line_len, start, end);
}
