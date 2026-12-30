/*
 * Manual verification of the VAD / diarization / speaker-attributed bindings.
 * Needs models, so it skips unless the paths are provided:
 *
 *   PRK_LIB=...parakeet.dll PRK_BUNDLE=...parakeet-bundle-standard.gguf \
 *   PRK_CLIP=...16k-mono.wav
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "parakeet-api.h"
#include "parakeet-attrib.h"

static int failures;

#define CHECK(cond, what)                                                                          \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			printf("FAIL: %s\n", what);                                                \
			failures++;                                                                \
		}                                                                                  \
	} while (0)

static float *read_wav_16k_mono(const char *path, size_t *frames)
{
	FILE *f;
	long size;
	unsigned char *buf;
	size_t off = 12, len = 0;
	unsigned char *data = NULL;
	float *pcm;
	size_t n, i;

	f = fopen(path, "rb");
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	size = ftell(f);
	fseek(f, 0, SEEK_SET);
	buf = malloc((size_t)size);
	if (!buf || fread(buf, 1, (size_t)size, f) != (size_t)size) {
		fclose(f);
		free(buf);
		return NULL;
	}
	fclose(f);

	while (off + 8 <= (size_t)size) {
		unsigned clen = buf[off + 4] | (buf[off + 5] << 8) | (buf[off + 6] << 16) |
				((unsigned)buf[off + 7] << 24);
		if (!memcmp(buf + off, "data", 4)) {
			data = buf + off + 8;
			len = clen;
			break;
		}
		off += 8 + clen + (clen & 1);
	}

	if (!data || len < 2) {
		free(buf);
		return NULL;
	}

	n = len / 2;
	pcm = malloc(n * sizeof(float));
	for (i = 0; i < n; ++i) {
		short s = (short)(data[i * 2] | (data[i * 2 + 1] << 8));
		pcm[i] = (float)s / 32768.0f;
	}
	free(buf);
	*frames = n;
	return pcm;
}

static int count_occurrences(const char *haystack, const char *needle)
{
	int n = 0;
	const char *p = haystack;
	while ((p = strstr(p, needle)) != NULL) {
		n++;
		p += strlen(needle);
	}
	return n;
}

int main(void)
{
	const char *lib = getenv("PRK_LIB");
	const char *bundle = getenv("PRK_BUNDLE");
	const char *clip = getenv("PRK_CLIP");
	char err[512] = {0};
	static char out[65536];
	pc_parakeet *asr;
	pc_pk_vad *vad;
	pc_pk_diar *diar;
	pc_pk_sas *sas;
	float *pcm;
	size_t frames = 0, off;

	if (!lib || !bundle || !clip) {
		printf("skip: set PRK_LIB, PRK_BUNDLE and PRK_CLIP\n");
		return 0;
	}

	pcm = read_wav_16k_mono(clip, &frames);
	if (!pcm) {
		printf("FAIL: cannot read %s\n", clip);
		return 1;
	}
	printf("clip: %.2fs\n", (double)frames / 16000.0);

	asr = pc_pk_open(lib, bundle, "asr", err, sizeof(err));
	CHECK(asr != NULL, err);
	if (!asr) {
		free(pcm);
		return 1;
	}

	/* 1.1 VAD stream on the bundle's vad component */
	vad = pc_pk_vad_open(lib, bundle, "vad", err, sizeof(err));
	CHECK(vad != NULL, err);
	if (vad) {
		int starts = 0, ends = 0;
		for (off = 0; off < frames; off += 4800) {
			size_t n = frames - off < 4800 ? frames - off : 4800;
			if (pc_pk_vad_feed(vad, pcm + off, n, out, sizeof(out), err, sizeof(err)) == 0) {
				starts += count_occurrences(out, "\"type\":\"start\"");
				ends += count_occurrences(out, "\"type\":\"end\"");
			} else {
				CHECK(0, err);
				break;
			}
		}
		printf("vad: %d start / %d end events\n", starts, ends);
		CHECK(starts > 0, "VAD produced no start events");
		CHECK(ends > 0, "VAD produced no end events");
		pc_pk_vad_close(vad);
	}

	/* 1.2 diarized transcription */
	diar = pc_pk_diar_open(lib, bundle, "diar", err, sizeof(err));
	CHECK(diar != NULL, err);
	if (diar) {
		if (pc_pk_transcribe_diarized_json(asr, diar, pcm, frames, 16000, out, sizeof(out),
						   err, sizeof(err)) == 0) {
			printf("diarized: %.120s...\n", out);
			CHECK(strstr(out, "\"utterances\"") != NULL, "no utterances key");
			CHECK(strstr(out, "\"speaker\"") != NULL, "no speaker field");
		} else {
			CHECK(0, err);
		}

		/* 1.2b streaming diarization wrapper */
		{
			pc_pk_diar_stream *ds = pc_pk_diar_stream_open(diar, 2, err, sizeof(err));
			CHECK(ds != NULL, err);
			if (ds) {
				int total_ended = 0;
				for (off = 0; off < frames; off += 4800) {
					size_t n = frames - off < 4800 ? frames - off : 4800;
					pc_diar_segment segs[32], active[32];
					int nseg = 0, na = 0;

					if (pc_pk_diar_stream_feed(ds, pcm + off, n, (off + n) >= frames,
								   segs, 32, &nseg, err, sizeof(err)) != 0) {
						CHECK(0, err);
						break;
					}
					total_ended += nseg;
					if (pc_pk_diar_stream_active(ds, active, 32, &na, err,
								     sizeof(err)) != 0) {
						CHECK(0, err);
						break;
					}
				}
				printf("diar stream: %d ended segments, time %.2fs\n", total_ended,
				       (double)pc_pk_diar_stream_time(ds));
				CHECK(total_ended > 0, "streaming diarization produced no segments");
				pc_pk_diar_stream_close(ds);
			}
		}

		/* 1.3 speaker-attributed streaming */
		sas = pc_pk_sas_open(asr, diar, 2 /* very low */, err, sizeof(err));
		CHECK(sas != NULL, err);
		if (sas) {
			int utterances = 0;
			for (off = 0; off < frames; off += 4800) {
				size_t n = frames - off < 4800 ? frames - off : 4800;
				int last = (off + n) >= frames;
				if (pc_pk_sas_feed(sas, pcm + off, n, last, out, sizeof(out), err,
						   sizeof(err)) != 0) {
					CHECK(0, err);
					break;
				}
				utterances += count_occurrences(out, "\"text\":");
			}
			printf("sas: %d utterance(s)\n", utterances);
			CHECK(utterances > 0, "speaker-attributed streaming produced nothing");
			pc_pk_sas_close(sas);
		}
		pc_pk_diar_close(diar);
	}

	pc_pk_close(asr);
	free(pcm);

	if (failures) {
		printf("%d check(s) failed\n", failures);
		return 1;
	}
	printf("attribution bindings: all checks passed\n");
	return 0;
}
