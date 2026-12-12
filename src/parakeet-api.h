#pragma once

#include <stddef.h>

/*
 * Dynamic binding to the user-supplied parakeet.dll.
 *
 * Link-time linking is impossible: the library, its ggml-*.dll siblings and the
 * model are supplied by the user at runtime. The DLL directory is added to the
 * search path first so the CUDA/ggml dependencies resolve without touching PATH.
 */
typedef struct pc_parakeet pc_parakeet;

/* Returns NULL on failure and fills `err`. `component` may be NULL. */
pc_parakeet *pc_pk_open(const char *library_path, const char *model_path, const char *component,
			char *err, size_t err_len);

void pc_pk_close(pc_parakeet *pk);

int pc_pk_abi(const pc_parakeet *pk);

/* Transcribes mono 16 kHz float PCM into `out` (NUL-terminated).
 * Returns 0 on success, -1 on failure (fills `err`). */
int pc_pk_transcribe(pc_parakeet *pk, const float *pcm, size_t frames, int sample_rate,
		     const char *language, char *out, size_t out_len, char *err, size_t err_len);
