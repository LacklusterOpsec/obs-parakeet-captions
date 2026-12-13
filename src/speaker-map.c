/*
 * speaker-map.c - index-to-label mapping and turn grouping. See speaker-map.h.
 */

#include "speaker-map.h"

#include <string.h>

int pc_speaker_map_label(pc_speaker_map *m, int index)
{
	size_t slots = sizeof(m->map) / sizeof(m->map[0]);

	if (!m || index < 0 || (size_t)index >= slots)
		return 0;

	if (m->map[index] == 0) {
		if ((size_t)m->count >= slots)
			return 0;
		m->map[index] = ++m->count;
	}
	return m->map[index];
}

int pc_turn_continues(const char *last_label, const char *label, double gap)
{
	if (!last_label || !label || !last_label[0] || !label[0])
		return 0;
	if (gap < 0.0 || gap >= PC_TURN_GAP_SECONDS)
		return 0;
	return strcmp(last_label, label) == 0;
}
