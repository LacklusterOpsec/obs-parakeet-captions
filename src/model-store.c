/*
 * model-store.c - where downloaded models live, what licence they carry, and
 * whether a local copy matches the published digest.
 */

#include "model-store.h"

#include <windows.h>
#include <shlobj.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "sha256.h"

#define PLUGIN_CONFIG_DIR "obs-studio\\plugin_config\\obs-parakeet-captions"

void pc_config_dir(char *out, size_t len)
{
	char base[MAX_PATH] = {0};
	DWORD got = GetEnvironmentVariableA("APPDATA", base, (DWORD)sizeof(base));

	if (got == 0 || got >= sizeof(base)) {
		if (FAILED(SHGetFolderPathA(NULL, CSIDL_APPDATA, NULL, 0, base)))
			base[0] = '\0';
	}
	if (!base[0]) {
		snprintf(out, len, ".");
		return;
	}
	snprintf(out, len, "%s\\%s", base, PLUGIN_CONFIG_DIR);
}

void pc_models_dir(char *out, size_t len)
{
	char base[MAX_PATH] = {0};
	const char *override = getenv("PC_MODELS_DIR");
	DWORD got;

	/* Tests point this at a scratch directory instead of the real one. */
	if (override && *override) {
		snprintf(out, len, "%s", override);
		return;
	}

	got = GetEnvironmentVariableA("APPDATA", base, (DWORD)sizeof(base));
	if (got == 0 || got >= sizeof(base)) {
		/* Fall back to the shell's known folder if APPDATA is not set. */
		if (FAILED(SHGetFolderPathA(NULL, CSIDL_APPDATA, NULL, 0, base)))
			base[0] = '\0';
	}

	if (!base[0]) {
		snprintf(out, len, "models");
		return;
	}

	snprintf(out, len, "%s\\%s\\models", base, PLUGIN_CONFIG_DIR);
}

int pc_model_path(const char *filename, char *out, size_t len)
{
	char dir[512];

	if (!filename || !*filename)
		return -1;

	pc_models_dir(dir, sizeof(dir));
	snprintf(out, len, "%s\\%s", dir, filename);
	return 0;
}

/* Longest match wins, so check the specific families before the generic ones. */
static const struct {
	const char *prefix;
	const char *label;
} licences[] = {
	{"nemotron-labs-unified-asr-", "OpenMDW-1.1 (NVIDIA)"},
	{"nemotron-", "OpenMDW-1.1 (NVIDIA)"},
	{"realtime_eou_", "NVIDIA Open Model License"},
	{"ultra-", "CC-BY-4.0 (Moondream, NVIDIA)"},
	{"redux-", "CC-BY-4.0 (Moondream, NVIDIA)"},
	{"phonon-", "CC-BY-4.0 (Fermion Research, NVIDIA)"},
	{"silero-vad", "MIT (Silero Team)"},
	{"parakeet-bundle-", "mixed, per component (see repository)"},
	{"tdt_ctc-", "CC-BY-4.0 (NVIDIA)"},
	{"tdt-", "CC-BY-4.0 (NVIDIA)"},
	{"ctc-", "CC-BY-4.0 (NVIDIA)"},
	{"rnnt-", "CC-BY-4.0 (NVIDIA)"},
};

const char *pc_model_licence(const char *filename)
{
	size_t i;

	if (!filename)
		return "unknown";

	for (i = 0; i < sizeof(licences) / sizeof(licences[0]); ++i)
		if (strncmp(filename, licences[i].prefix, strlen(licences[i].prefix)) == 0)
			return licences[i].label;

	return "unknown";
}

/*
 * Speed/quality heuristic for the Models tab. Base scores describe the q8_0
 * family member on the project's CUDA target and come from the parakeet.cpp
 * quantization/performance notes plus README measurements: 0.6B TDT models
 * are slower than 110M/120M models but more accurate; the 1.1B models are the
 * offline-quality tier; streaming EOU is fastest to first words. Quantization
 * factors reflect the documented accuracy/size trade-off (q8_0 is the baseline;
 * q4_k costs roughly 1% WER; f16 is larger/slower on GPU; packed is CPU-first).
 * Unknown and helper files deliberately have no estimate.
 */
typedef struct {
	const char *prefix;
	double speed;
	double quality;
} model_rating_profile;

static const model_rating_profile rating_profiles[] = {
	/* Live / streaming first */
	{"realtime_eou_120m-v1", 10.0, 7.5},
	{"nemotron-3.5-asr-streaming-0.6b", 5.8, 9.0},
	{"nemotron-labs-unified-asr-0.6b", 5.0, 8.8},
	/* Offline / segmented */
	{"tdt_ctc-110m", 10.0, 7.0},
	{"tdt-0.6b-v2", 7.5, 8.5},
	{"tdt-0.6b-v3", 7.5, 8.8},
	{"tdt-1.1b", 5.5, 9.2},
	{"tdt_ctc-1.1b", 5.4, 9.3},
	{"ctc-1.1b", 5.8, 8.9},
	{"ctc-0.6b", 8.0, 8.0},
	{"rnnt-1.1b", 5.5, 9.0},
	{"rnnt-0.6b", 7.5, 8.0},
	{"phonon-2.5-english", 7.0, 8.6},
	{"phonon-2.5", 7.0, 8.7},
	{"ultra", 7.2, 9.0},
	{"redux", 6.8, 8.6},
	/* All-in-one bundles */
	{"parakeet-bundle-moondream-redux", 7.5, 8.5},
	{"parakeet-bundle-small", 9.5, 7.3},
	{"parakeet-bundle-standard", 7.2, 8.8},
};

static int rating_has_prefix(const char *name, const char *prefix)
{
	return _strnicmp(name, prefix, strlen(prefix)) == 0;
}

static int rating_trim_suffix(char *name, const char *suffix)
{
	size_t n = strlen(name);
	size_t m = strlen(suffix);

	if (n >= m && _stricmp(name + n - m, suffix) == 0) {
		name[n - m] = '\0';
		return 1;
	}
	return 0;
}

int pc_model_rate(const char *filename, pc_model_rating *out)
{
	char base[256];
	const char *leaf;
	const char *slash;
	const char *backslash;
	double speed_mult = 1.0;
	double quality_mult = 1.0;
	size_t i;

	if (!out)
		return 0;
	out->speed = 0.0;
	out->quality = 0.0;
	out->score = 0.0;
	if (!filename || !*filename)
		return 0;

	slash = strrchr(filename, '/');
	backslash = strrchr(filename, '\\');
	leaf = filename;
	if (slash && slash + 1 > leaf)
		leaf = slash + 1;
	if (backslash && backslash + 1 > leaf)
		leaf = backslash + 1;

	snprintf(base, sizeof(base), "%s", leaf);
	if (strlen(base) > 5 && _stricmp(base + strlen(base) - 5, ".gguf") == 0)
		base[strlen(base) - 5] = '\0';

	/* Quantization suffix on the family name. */
	if (rating_trim_suffix(base, "-f32")) {
		speed_mult = 0.78;
		quality_mult = 1.005;
	} else if (rating_trim_suffix(base, "-f16")) {
		speed_mult = 0.88;
		quality_mult = 1.005;
	} else if (rating_trim_suffix(base, "-q8_0")) {
		speed_mult = 1.00;
		quality_mult = 1.00;
	} else if (rating_trim_suffix(base, "-q6_k")) {
		speed_mult = 0.97;
		quality_mult = 0.99;
	} else if (rating_trim_suffix(base, "-q5_k")) {
		speed_mult = 0.93;
		quality_mult = 0.97;
	} else if (rating_trim_suffix(base, "-q4_k")) {
		speed_mult = 0.89;
		quality_mult = 0.91;
	} else if (rating_trim_suffix(base, "-packed")) {
		speed_mult = 1.08;
		quality_mult = 0.96;
	}

	/* Helper models are not captioning ASR models. */
	if (rating_has_prefix(base, "silero-vad") || rating_has_prefix(base, "ultra-vad") ||
	    rating_has_prefix(base, "redux-vad") ||
	    rating_has_prefix(base, "nemotron-3-diarization"))
		return 0;

	for (i = 0; i < sizeof(rating_profiles) / sizeof(rating_profiles[0]); ++i) {
		if (rating_has_prefix(base, rating_profiles[i].prefix)) {
			double speed = rating_profiles[i].speed * speed_mult;
			double quality = rating_profiles[i].quality * quality_mult;
			if (speed > 10.0)
				speed = 10.0;
			if (quality > 10.0)
				quality = 10.0;
			out->speed = speed;
			out->quality = quality;
			out->score = sqrt(speed * quality);
			return 1;
		}
	}
	return 0;
}

unsigned long long pc_model_partial_size(const char *filename)
{
	char path[600];
	WIN32_FILE_ATTRIBUTE_DATA info;

	if (pc_model_path(filename, path, sizeof(path)) != 0)
		return 0;
	snprintf(path + strlen(path), sizeof(path) - strlen(path), ".part");

	if (!GetFileAttributesExA(path, GetFileExInfoStandard, &info))
		return 0;
	return ((unsigned long long)info.nFileSizeHigh << 32) | info.nFileSizeLow;
}

pc_local_state pc_model_local_brief(const char *filename)
{
	char path[600];
	WIN32_FILE_ATTRIBUTE_DATA info;

	if (pc_model_path(filename, path, sizeof(path)) != 0)
		return PC_LOCAL_NONE;

	if (GetFileAttributesExA(path, GetFileExInfoStandard, &info))
		return PC_LOCAL_PRESENT;
	return pc_model_partial_size(filename) > 0 ? PC_LOCAL_PARTIAL : PC_LOCAL_NONE;
}

int pc_model_local_files(pc_local_file *out, int max_entries)
{
	char dir[512], pattern[600];
	WIN32_FIND_DATAA found;
	HANDLE search;
	int count = 0;

	if (!out || max_entries <= 0)
		return 0;

	pc_models_dir(dir, sizeof(dir));
	snprintf(pattern, sizeof(pattern), "%s\\*.gguf", dir);

	search = FindFirstFileA(pattern, &found);
	if (search == INVALID_HANDLE_VALUE)
		return 0;

	do {
		if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			continue;
		if (count >= max_entries)
			break;

		snprintf(out[count].name, sizeof(out[count].name), "%s", found.cFileName);
		out[count].size = ((unsigned long long)found.nFileSizeHigh << 32) |
				  found.nFileSizeLow;
		count++;
	} while (FindNextFileA(search, &found));

	FindClose(search);
	return count;
}

pc_local_state pc_model_local_state(const char *filename, const char *sha256){
	char path[600];
	char hex[65];
	WIN32_FILE_ATTRIBUTE_DATA info;

	if (pc_model_path(filename, path, sizeof(path)) != 0)
		return PC_LOCAL_NONE;

	if (!GetFileAttributesExA(path, GetFileExInfoStandard, &info)) {
		if (pc_model_partial_size(filename) > 0)
			return PC_LOCAL_PARTIAL;
		return PC_LOCAL_NONE;
	}

	if (!sha256 || strlen(sha256) != 64)
		return PC_LOCAL_PRESENT;

	if (pc_sha256_file(path, hex, sizeof(hex)) != 0)
		return PC_LOCAL_MISMATCH;

	return _stricmp(hex, sha256) == 0 ? PC_LOCAL_PRESENT : PC_LOCAL_MISMATCH;
}
