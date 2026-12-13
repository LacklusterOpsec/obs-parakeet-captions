#pragma once

#include <stddef.h>

/* Parsers for the JSON documents parakeet.cpp returns for VAD and speaker
 * attribution. Kept separate from the worker so they can be tested against
 * captured documents without a library or a model. */

typedef enum {
	PC_VAD_START = 1,
	PC_VAD_END = 2,
} pc_vad_event_type;

typedef struct {
	pc_vad_event_type type;
	double time; /* seconds, relative to the stream start (may precede this call) */
	int frame;   /* absolute frame index when reported, else -1 */
} pc_vad_event;

/* Parses {"frame_sec":…,"first_frame":…,"events":[{"type":"start","time":…},…]}.
 * Returns the event count (0 when the document has no events), or -1 when the
 * document is malformed or `out` is too small for all of them. */
int pc_vad_parse(const char *json, pc_vad_event *out, int max_events, double *frame_sec);

typedef struct {
	int speaker; /* model index, -1 when the document has no speaker field */
	char text[512];
	double start;
	double end;
	float conf;
} pc_utterance;

/* Parses either diarized transcription output
 *   {"speakers":2,"utterances":[{"speaker":0,"text":…,"start":…,"end":…}]}
 * or speaker-attributed streaming output
 *   {"utterances":[{"speaker":0,"text":…,"start":…,"end":…}]}
 * Returns the utterance count (0 when there are none), or -1 when malformed.
 * `speakers` receives the top-level speaker count when present, else -1. */
int pc_utt_parse(const char *json, pc_utterance *out, int max_utterances, int *speakers);
