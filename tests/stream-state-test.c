/*
 * stream-state-test.c - streaming JSON parser/commit state, model-free.
 */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "stream-state.h"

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

static void test_open_word_then_finalize_then_eou(void)
{
	pc_stream_state s;
	char partial[256], line[256];
	double start = 0, end = 0;
	int rc;

	pc_stream_state_init(&s, 1);

	/* Open word tokens arrive before the word list. */
	rc = pc_stream_state_feed(
		&s, "{\"text\":\"hello wor\",\"eou\":0,\"events\":[],\"words\":[]}", 0.4);
	check("open word feed ok", rc == 0);
	pc_stream_state_partial(&s, partial, sizeof(partial));
	check("open word visible", strcmp(partial, "hello wor") == 0);

	/* The word finalizes; text delta carries only the open word's end. */
	rc = pc_stream_state_feed(
		&s,
		"{\"text\":\"ld\",\"eou\":0,\"events\":[],\"words\":[{\"w\":\"hello\",\"start\":0.1,\"end\":0.3}]}",
		0.6);
	check("finalized word feed ok", rc == 0);
	pc_stream_state_partial(&s, partial, sizeof(partial));
	check("partial keeps open word without duplication",
	      strcmp(partial, "hello world") == 0);

	/* EOU flushes the trailing word in the same document. */
	rc = pc_stream_state_feed(
		&s,
		"{\"text\":\"\",\"eou\":1,\"events\":[{\"type\":\"eou\",\"frame\":10,\"t\":1.0}],"
		"\"words\":[{\"w\":\"world\",\"start\":0.4,\"end\":0.7}]}",
		1.0);
	check("eou feed ok", rc == 0);
	check("eou pending", pc_stream_state_has_eou(&s));
	check("eou line committed",
	      pc_stream_state_take_eou_line(&s, line, sizeof(line), &start, &end) == 1);
	check("eou line text", strcmp(line, "hello world") == 0);
	check("eou timing start", fabs(start - 0.1) < 0.001);
	check("eou timing end at boundary", fabs(end - 1.0) < 0.001);
	pc_stream_state_partial(&s, partial, sizeof(partial));
	check("partial cleared after commit", partial[0] == '\0');
}

static void test_old_runtime_late_trailing_word_not_split(void)
{
	pc_stream_state s;
	char partial[256], line[256];
	double start = 0, end = 0;

	pc_stream_state_init(&s, 0);
	pc_stream_state_feed(&s, "{\"text\":\"one two\",\"eou\":1,\"events\":[{\"type\":\"eou\",\"t\":2.0}],\"words\":[{\"w\":\"one\",\"start\":0.2,\"end\":0.5}]}", 2.0);
	check("old runtime commits from text at eou",
	      pc_stream_state_take_eou_line(&s, line, sizeof(line), &start, &end) == 1 &&
		      strcmp(line, "one two") == 0);

	/* Late trailing word from the old runtime arrives with the next word. */
	pc_stream_state_feed(&s,
			     "{\"text\":\" next\",\"eou\":0,\"events\":[],"
			     "\"words\":[{\"w\":\"two\",\"start\":1.2,\"end\":1.5},"
			     "{\"w\":\"next\",\"start\":2.2,\"end\":2.5}]}",
			     2.6);
	pc_stream_state_partial(&s, partial, sizeof(partial));
	check("late trailing word dropped, next word kept", strcmp(partial, "next") == 0);
}

static void test_silence_after_eou_and_max_line(void)
{
	pc_stream_state s;
	char line[256];
	double start = 0, end = 0;

	pc_stream_state_init(&s, 1);
	pc_stream_state_feed(&s, "{\"text\":\"hi\",\"eou\":1,\"events\":[{\"type\":\"eou\",\"t\":1.0}],\"words\":[]}", 1.0);
	check("silence after eou commits",
	      pc_stream_state_take_eou_line(&s, line, sizeof(line), &start, &end) == 1 &&
		      strcmp(line, "hi") == 0);

	pc_stream_state_feed(&s, "{\"text\":\"long talk\",\"eou\":0,\"events\":[],\"words\":[]}", 2.0);
	check("max line not before limit",
	      pc_stream_state_take_max_line(&s, 4.9, 3, line, sizeof(line), &start, &end) == 0);
	check("max line commits at limit",
	      pc_stream_state_take_max_line(&s, 5.0, 3, line, sizeof(line), &start, &end) == 1 &&
		      strcmp(line, "long talk") == 0);
}

static void test_malformed(void)
{
	pc_stream_state s;

	pc_stream_state_init(&s, 1);
	check("truncated words rejected",
	      pc_stream_state_feed(&s, "{\"text\":\"x\",\"words\":[{\"w\":\"a\"", 0.1) == -1);
}

int main(void)
{
	test_open_word_then_finalize_then_eou();
	test_old_runtime_late_trailing_word_not_split();
	test_silence_after_eou_and_max_line();
	test_malformed();

	printf("%s\n", failures ? "stream-state: FAILED" : "stream-state: all checks passed");
	return failures ? 1 : 0;
}
