#pragma once

/* Speaker labels are presentation: the model reports an integer index, the
 * plugin shows a stable "Speaker N" per filter instance. */
typedef struct {
	int map[16]; /* model index -> 1-based label, 0 when unassigned */
	int count;   /* labels handed out so far */
} pc_speaker_map;

/* Returns the 1-based label for `index`, assigning the next number on first
 * sight. Returns 0 for an invalid index or when the map is full. Numbering is
 * by first appearance and stays stable for the session, including when a
 * speaker returns after someone else has talked. */
int pc_speaker_map_label(pc_speaker_map *m, int index);

/* Consecutive utterances by the same speaker are one turn when the gap between
 * them is under 1.5 s; the label is not repeated. */
#define PC_TURN_GAP_SECONDS 1.5

int pc_turn_continues(const char *last_label, const char *label, double gap);
