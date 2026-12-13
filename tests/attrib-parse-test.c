/*
 * attrib-parse-test.c - parsers for captured VAD and diarization documents.
 *
 * The documents below are the shapes parakeet.cpp produces (ABI 11). They are
 * inline so the test needs no model, library or network.
 */

#include <stdio.h>
#include <string.h>

#include "attrib-parse.h"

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

static void test_vad(void)
{
	static const char *doc =
		"{\"frame_sec\":0.032,\"first_frame\":100,\"events\":["
		"{\"type\":\"start\",\"time\":3.20,\"frame\":100},"
		"{\"type\":\"end\",\"time\":4.48,\"frame\":140}]}";
	static const char *empty = "{\"frame_sec\":0.032,\"first_frame\":0,\"events\":[]}";
	static const char *none = "{\"frame_sec\":0.032}";
	static const char *trunc = "{\"events\":[{\"type\":\"start\",\"time\":1.0}";
	pc_vad_event events[8];
	double frame_sec = 0.0;
	int count;

	count = pc_vad_parse(doc, events, 8, &frame_sec);
	check("vad: two events", count == 2);
	check("vad: frame_sec", frame_sec > 0.031 && frame_sec < 0.033);
	check("vad: start type/time", events[0].type == PC_VAD_START && events[0].time > 3.19 &&
					      events[0].time < 3.21);
	check("vad: start frame", events[0].frame == 100);
	check("vad: end type/time", events[1].type == PC_VAD_END && events[1].time > 4.47 &&
					    events[1].time < 4.49);

	check("vad: empty array", pc_vad_parse(empty, events, 8, NULL) == 0);
	check("vad: missing array is not an error", pc_vad_parse(none, events, 8, NULL) == 0);
	check("vad: truncated is an error", pc_vad_parse(trunc, events, 8, NULL) == -1);

	/* A late start may precede the block just fed; the value must survive. */
	{
		static const char *late = "{\"events\":[{\"type\":\"start\",\"time\":0.40}]}";
		count = pc_vad_parse(late, events, 8, NULL);
		check("vad: late start kept", count == 1 && events[0].time > 0.39 && events[0].time < 0.41);
	}
}

static void test_utterances(void)
{
	static const char *diarized =
		"{\"speakers\":2,\"utterances\":["
		"{\"speaker\":0,\"text\":\"hello there\",\"start\":0.48,\"end\":1.92,\"conf\":0.91},"
		"{\"speaker\":1,\"text\":\"hi\",\"start\":2.10,\"end\":2.55,\"conf\":0.80}]}";
	static const char *streamed =
		"{\"utterances\":[{\"speaker\":1,\"text\":\"a \\\"quoted\\\" word\","
		"\"start\":1.0,\"end\":2.0}]}";
	static const char *empty = "{\"utterances\":[]}";
	static const char *trunc = "{\"utterances\":[{\"speaker\":0,\"text\":\"x\"}";
	pc_utterance utts[8];
	int speakers = 0, count;

	count = pc_utt_parse(diarized, utts, 8, &speakers);
	check("utts: two utterances", count == 2);
	check("utts: speaker count", speakers == 2);
	check("utts: first text", strcmp(utts[0].text, "hello there") == 0);
	check("utts: first speaker", utts[0].speaker == 0);
	check("utts: first times", utts[0].start > 0.47 && utts[0].end < 1.93);
	check("utts: second speaker", utts[1].speaker == 1);
	check("utts: confidence", utts[0].conf > 0.90 && utts[0].conf < 0.92);

	count = pc_utt_parse(streamed, utts, 8, &speakers);
	check("utts: streamed document", count == 1 && speakers == -1);
	check("utts: escaped quotes", strcmp(utts[0].text, "a \"quoted\" word") == 0);

	check("utts: empty", pc_utt_parse(empty, utts, 8, &speakers) == 0 && speakers == -1);
	check("utts: truncated is an error", pc_utt_parse(trunc, utts, 8, NULL) == -1);
	check("utts: null document", pc_utt_parse(NULL, utts, 8, NULL) == -1);
}

int main(void)
{
	test_vad();
	test_utterances();

	printf("%s\n", failures ? "attrib-parse: FAILED" : "attrib-parse: all checks passed");
	return failures ? 1 : 0;
}
