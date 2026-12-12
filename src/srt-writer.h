#pragma once

/* Minimal SRT writer: cues accumulate in memory and the file is rewritten on
 * every add, so a reader never sees a half-written cue. Times are stream-relative
 * seconds plus the configured offset. */
typedef struct pc_srt pc_srt;

pc_srt *pc_srt_open(const char *path, double offset_s);
void pc_srt_add(pc_srt *srt, double start_s, double end_s, const char *text);
void pc_srt_close(pc_srt *srt);
int pc_srt_count(const pc_srt *srt);
