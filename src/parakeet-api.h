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

/* Like pc_pk_open, but before loading the model optionally selects the
 * process-wide runtime device. `device` is "" (auto), "cpu", or a runtime
 * device name such as "CUDA0"/"Vulkan1". `allow_reset` must be nonzero only
 * when no other model/context from this runtime is alive (switching resets the
 * global backend). Older runtimes without the device API fall back to setting
 * PARAKEET_DEVICE in the environment. */
pc_parakeet *pc_pk_open_device(const char *library_path, const char *model_path,
			       const char *component, const char *device, int allow_reset,
			       char *err, size_t err_len);

void pc_pk_close(pc_parakeet *pk);

int pc_pk_abi(const pc_parakeet *pk);
const char *pc_pk_active_device(const pc_parakeet *pk);

/* Enumerates GPU/CPU devices known to the runtime library. Returns the number
 * of devices copied (0 when the library or device API is unavailable). */
typedef struct {
	char name[48];
	char description[160];
	char type[16]; /* "cpu", "gpu", "igpu", "accel", "meta" */
} pc_pk_device;

int pc_pk_devices(const char *library_path, pc_pk_device *out, int max_devices);

/* Opaque ASR context, for modules that combine it with another model
 * (diarization, speaker-attributed streaming). */
void *pc_pk_ctx(pc_parakeet *pk);

/* Transcribes mono 16 kHz float PCM into `out` (NUL-terminated).
 * Returns 0 on success, -1 on failure (fills `err`). */
int pc_pk_transcribe(pc_parakeet *pk, const float *pcm, size_t frames, int sample_rate,
		     const char *language, char *out, size_t out_len, char *err, size_t err_len);

/* Cache-aware streaming session (EOU models). NULL when the model cannot stream. */
typedef struct pc_pk_stream pc_pk_stream;

#define PC_PK_STREAM_CAP_EOU_EVENTS 1
#define PC_PK_STREAM_CAP_EOU_FLUSHES_WORD 2

pc_pk_stream *pc_pk_stream_open(pc_parakeet *pk, const char *language);

/* Capability bits reported by the loaded runtime (0 when unavailable). */
int pc_pk_stream_caps(const pc_parakeet *pk);

/* Clears stream audio/state/text while keeping the stream open. Returns 0 on
 * success, -1 when the runtime does not expose stream reset or it fails. */
int pc_pk_stream_reset(pc_pk_stream *s);

/* Feeds 16 kHz mono PCM. Copies the JSON document into `out`:
 *   {"text":...,"eou":0/1,"eob":0/1,"events":[...],"words":[{"w","start","end"},...]}
 * Returns 0 on success, -1 on failure. */
int pc_pk_stream_feed(pc_pk_stream *s, const float *pcm, size_t frames, char *out, size_t out_len,
		      char *err, size_t err_len);

/* Flushes the tail; same JSON shape, "eou" typically 0. */
int pc_pk_stream_finalize(pc_pk_stream *s, char *out, size_t out_len, char *err, size_t err_len);

void pc_pk_stream_close(pc_pk_stream *s);

/* --- VAD ------------------------------------------------------------- */
typedef struct pc_pk_vad pc_pk_vad;

/* Loads a VAD model (standalone Silero GGUF, or a bundle's `vad` component) and
 * opens a 16 kHz streaming session. NULL on failure, reason in `err`. */
pc_pk_vad *pc_pk_vad_open(const char *library_path, const char *model_path,
			  const char *component, char *err, size_t err_len);

/* Feeds 16 kHz mono PCM. Copies the VAD JSON into `out`:
 *   {"frame_sec":0.032,"first_frame":N,"events":[{"type":"start","time":…},…]}
 * Events are reported late: a start may precede this call. */
int pc_pk_vad_feed(pc_pk_vad *v, const float *pcm, size_t frames, char *out, size_t out_len,
		   char *err, size_t err_len);

void pc_pk_vad_close(pc_pk_vad *v);

/* --- Speaker attribution --------------------------------------------- */
typedef struct pc_pk_diar pc_pk_diar;

/* Loads a diarization model (e.g. the bundle's `diar` component). */
pc_pk_diar *pc_pk_diar_open(const char *library_path, const char *model_path,
			    const char *component, char *err, size_t err_len);
void pc_pk_diar_close(pc_pk_diar *diar);

/* ASR + diarization over one segment; copies the JSON document:
 *   {"speakers":N,"utterances":[{"speaker":0,"text":…,"start":…,"end":…}]} */
int pc_pk_transcribe_diarized_json(pc_parakeet *asr, pc_pk_diar *diar, const float *pcm,
				   size_t frames, int sample_rate, char *out, size_t out_len,
				   char *err, size_t err_len);

/* Speaker-attributed streaming ASR (requires an ASR and a diarization model).
 * `latency` is 0=model, 1=low, 2=very low, 3=ultra low. */
typedef struct pc_pk_sas pc_pk_sas;

pc_pk_sas *pc_pk_sas_open(pc_parakeet *asr, pc_pk_diar *diar, int latency, char *err,
			  size_t err_len);

/* Feeds 16 kHz mono PCM. Copies committed utterances as JSON into `out`:
 *   {"utterances":[{"speaker":0,"text":…,"start":…,"end":…},…]} */
int pc_pk_sas_feed(pc_pk_sas *s, const float *pcm, size_t frames, int is_last, char *out,
		   size_t out_len, char *err, size_t err_len);

void pc_pk_sas_close(pc_pk_sas *s);

/* --- Speaker encoder (identity) -------------------------------------- */
typedef struct pc_pk_speaker pc_pk_speaker;

/* Loads a speaker encoder: an explicit voice-detect GGUF, or a bundle's `voice`
 * component. With `component` NULL an explicit path is tried as a bundle first,
 * then as a standalone file. */
pc_pk_speaker *pc_pk_speaker_open(const char *library_path, const char *model_path,
				  const char *component, char *err, size_t err_len);

void pc_pk_speaker_close(pc_pk_speaker *speaker);

/* Embeds mono 16 kHz float PCM. Copies up to `out_cap` values into `out` and
 * returns the dimension, or -1 on failure (fills `err`). */
int pc_pk_speaker_embed(pc_pk_speaker *speaker, const float *pcm, size_t frames, float *out,
			int out_cap, char *err, size_t err_len);

/* Fingerprint of the encoder that produced the embeddings, for the persisted
 * bank: "voicedetect:<arch>:<name>:<dim>" and "sha256:<hex>". Empty when the
 * library does not report them. */
const char *pc_pk_speaker_family(const pc_pk_speaker *speaker);
const char *pc_pk_speaker_identity(const pc_pk_speaker *speaker);
