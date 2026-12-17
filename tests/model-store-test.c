/*
 * model-store-test.c - licence map, model directory, and local file states.
 *
 * Runs against PC_MODELS_DIR so it never touches the real model folder.
 */

#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <shlobj.h>

#include "model-store.h"
#include "sha256.h"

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

static void expect_licence(const char *file, const char *want)
{
	const char *got = pc_model_licence(file);

	if (strcmp(got, want) != 0)
		printf("     %s -> '%s' (want '%s')\n", file, got, want);
	check(file, strcmp(got, want) == 0);
}

static void write_file(const char *path, const void *data, size_t len, const char *mode)
{
	FILE *fp = fopen(path, mode);

	if (!fp)
		return;
	fwrite(data, 1, len, fp);
	fclose(fp);
}

int main(void)
{
	char dir[512], path[600], part[620], hex[65];
	const char *payload = "parakeet model stand-in";
	size_t len = strlen(payload);

	pc_models_dir(dir, sizeof(dir));
	if (!dir[0]) {
		printf("FAIL no model directory\n");
		return 1;
	}
	SHCreateDirectoryExA(NULL, dir, NULL);
	printf("model dir: %s\n", dir);

	expect_licence("tdt-0.6b-v3-q8_0.gguf", "CC-BY-4.0 (NVIDIA)");
	expect_licence("ctc-1.1b-f16.gguf", "CC-BY-4.0 (NVIDIA)");
	expect_licence("rnnt-0.6b-q4_k.gguf", "CC-BY-4.0 (NVIDIA)");
	expect_licence("realtime_eou_120m-v1-q8_0.gguf", "NVIDIA Open Model License");
	expect_licence("nemotron-3-diarization-q8_0.gguf", "OpenMDW-1.1 (NVIDIA)");
	expect_licence("nemotron-labs-unified-asr-0.6b-f16.gguf", "OpenMDW-1.1 (NVIDIA)");
	expect_licence("ultra-f16.gguf", "CC-BY-4.0 (Moondream, NVIDIA)");
	expect_licence("redux-vad.gguf", "CC-BY-4.0 (Moondream, NVIDIA)");
	expect_licence("phonon-2.5-q4_k.gguf", "CC-BY-4.0 (Fermion Research, NVIDIA)");
	expect_licence("silero-vad-f16.gguf", "MIT (Silero Team)");
	expect_licence("parakeet-bundle-standard.gguf", "mixed, per component (see repository)");
	expect_licence("mystery.gguf", "unknown");

	{
		pc_model_rating q8, f16, q4, v3, fast;
		check("rating: realtime q8_0 rated",
		      pc_model_rate("realtime_eou_120m-v1-q8_0.gguf", &q8) == 1);
		check("rating: realtime f16 rated",
		      pc_model_rate("realtime_eou_120m-v1-f16.gguf", &f16) == 1);
		check("rating: realtime q8_0 faster than f16", q8.speed > f16.speed);
		check("rating: realtime f16 slightly higher quality than q8_0",
		      f16.quality > q8.quality);
		check("rating: q4_k rated",
		      pc_model_rate("tdt-0.6b-v3-q4_k.gguf", &q4) == 1);
		check("rating: v3 rated",
		      pc_model_rate("tdt-0.6b-v3-q8_0.gguf", &v3) == 1);
		check("rating: q4_k lower quality than q8_0", q4.quality < v3.quality);
		check("rating: 110m rated",
		      pc_model_rate("tdt_ctc-110m-q8_0.gguf", &fast) == 1);
		check("rating: v3 quality above 110m", v3.quality > fast.quality);
		check("rating: v3 balance is a 0..10 score",
		      v3.score >= 0.0 && v3.score <= 10.0);
		check("rating: ultra rated",
		      pc_model_rate("ultra-q8_0.gguf", &q8) == 1);
		check("rating: redux-packed rated",
		      pc_model_rate("redux-packed.gguf", &q8) == 1);
		check("rating: bundle-standard rated",
		      pc_model_rate("parakeet-bundle-standard.gguf", &q8) == 1);
		check("rating: silero-vad is a helper", pc_model_rate("silero-vad-f16.gguf", &q8) == 0);
		check("rating: diarization is a helper",
		      pc_model_rate("nemotron-3-diarization-q8_0.gguf", &q8) == 0);
		check("rating: redux-vad is a helper", pc_model_rate("redux-vad.gguf", &q8) == 0);
		check("rating: ultra-vad is a helper",
		      pc_model_rate("ultra-vad-q8_0.gguf", &q8) == 0);
		check("rating: unknown has no estimate", pc_model_rate("mystery.gguf", &q8) == 0);
	}

	pc_model_path("state-test.gguf", path, sizeof(path));
	snprintf(part, sizeof(part), "%s.part", path);
	DeleteFileA(path);
	DeleteFileA(part);

	{
		pc_sha256 ctx;
		pc_sha256_init(&ctx);
		pc_sha256_update(&ctx, payload, len);
		pc_sha256_final(&ctx, hex, sizeof(hex));
	}

	check("absent file is NONE", pc_model_local_state("state-test.gguf", hex) == PC_LOCAL_NONE);

	/* A complete, correct file counts as present and is reused. */
	write_file(path, payload, len, "wb");
	check("matching file is PRESENT",
	      pc_model_local_state("state-test.gguf", hex) == PC_LOCAL_PRESENT);

	/* A file with the wrong digest is not selectable. */
	write_file(path, "different bytes", 15, "wb");
	check("wrong digest is MISMATCH",
	      pc_model_local_state("state-test.gguf", hex) == PC_LOCAL_MISMATCH);

	DeleteFileA(path);

	/* A partial download is resumable, not complete. */
	write_file(part, payload, len / 2, "wb");
	check("partial file is PARTIAL",
	      pc_model_local_state("state-test.gguf", hex) == PC_LOCAL_PARTIAL);
	check("partial size reported", pc_model_partial_size("state-test.gguf") == len / 2);

	/* Without a published digest, an existing file is accepted as-is. */
	write_file(path, payload, len, "wb");
	check("no digest -> PRESENT", pc_model_local_state("state-test.gguf", "") == PC_LOCAL_PRESENT);

	/* Local enumeration: the properties list must show files even when the
	 * catalogue is unavailable. */
	{
		pc_local_file files[8];
		char second[600];
		int count;

		snprintf(second, sizeof(second), "%s\\state-test-2.gguf", dir);
		write_file(second, payload, len, "wb");

		count = pc_model_local_files(files, 8);
		check("local enumeration finds both files", count == 2);
		{
			int found = 0, i;
			for (i = 0; i < count; ++i) {
				if (strcmp(files[i].name, "state-test.gguf") == 0 && files[i].size == len)
					found++;
				if (strcmp(files[i].name, "state-test-2.gguf") == 0)
					found++;
			}
			check("local enumeration reports names and sizes", found == 2);
		}
		DeleteFileA(second);
	}

	DeleteFileA(path);
	DeleteFileA(part);

	printf("%s\n", failures ? "model-store: FAILED" : "model-store: all checks passed");
	return failures ? 1 : 0;
}
