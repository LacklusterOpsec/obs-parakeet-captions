#pragma once

#include <stddef.h>

/*
 * Pure state for one cache-aware streaming session: parses parakeet's stream
 * JSON documents and turns the open-word text + finalized word timestamps into
 * partial text and committed lines. Kept free of OBS so it can be host-tested.
 */

#define PC_STREAM_MAX_WORDS 512
#define PC_STREAM_TEXT_MAX 4096
#define PC_STREAM_WORD_MAX 64

typedef struct {
	char w[PC_STREAM_WORD_MAX];
	float start;
	float end;
} pc_stream_word;

typedef struct {
	pc_stream_word words[PC_STREAM_MAX_WORDS];
	int word_count;
	char utterance[PC_STREAM_TEXT_MAX]; /* text deltas since last commit, incl. open word */
	double utterance_start;
	int have_utterance_start;
	float skip_until; /* drop late trailing words already covered by a committed line */
	int have_skip;
	float boundary;
	int eou_pending;
	int flushes_on_eou;
} pc_stream_state;

void pc_stream_state_init(pc_stream_state *s, int flushes_on_eou);

/* Parses one stream_feed_json/finalize_json document and updates the state.
 * `stream_now` is the stream position in seconds. Returns 0 on success, -1 when
 * the document is malformed (the state is left coherent for valid parts). */
int pc_stream_state_feed(pc_stream_state *s, const char *json, double stream_now);

/* Copies the current in-progress display text (trimmed), including the open
 * word, into `out`. */
void pc_stream_state_partial(pc_stream_state *s, char *out, size_t out_len);

int pc_stream_state_has_eou(const pc_stream_state *s);

/* Commits the pending EOU line; returns 1 and fills line/times when a line was
 * produced. `start`/`end` are stream-relative seconds. */
int pc_stream_state_take_eou_line(pc_stream_state *s, char *line, size_t line_len, double *start,
				  double *end);

/* Commits the current line when continuous speech reaches max_seconds. */
int pc_stream_state_take_max_line(pc_stream_state *s, double stream_now, int max_seconds,
				  char *line, size_t line_len, double *start, double *end);

/* Commits whatever remains at end of stream. */
int pc_stream_state_take_final_line(pc_stream_state *s, double stream_now, char *line,
				    size_t line_len, double *start, double *end);
