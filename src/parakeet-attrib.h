#pragma once

#include <stddef.h>

typedef struct pc_pk_diar pc_pk_diar;
typedef struct pc_pk_diar_stream pc_pk_diar_stream;

typedef struct {
	int speaker;
	double start;
	double end;
} pc_diar_segment;

/* Streaming diarization over live 16 kHz PCM. Returns NULL when the loaded
 * runtime does not export the streaming diarization API or the mode is invalid;
 * `err` explains the reason so the caller can fall back. */
pc_pk_diar_stream *pc_pk_diar_stream_open(pc_pk_diar *diar, int latency, char *err,
					  size_t err_len);
void pc_pk_diar_stream_close(pc_pk_diar_stream *s);

/* Feeds PCM; copies up to max_segments ended segments into out. */
int pc_pk_diar_stream_feed(pc_pk_diar_stream *s, const float *pcm, size_t frames, int is_last,
			   pc_diar_segment *out, int max_segments, int *count, char *err,
			   size_t err_len);

/* Copies currently open segments ("who is speaking now"). */
int pc_pk_diar_stream_active(pc_pk_diar_stream *s, pc_diar_segment *out, int max_segments,
			     int *count, char *err, size_t err_len);

float pc_pk_diar_stream_time(pc_pk_diar_stream *s);
