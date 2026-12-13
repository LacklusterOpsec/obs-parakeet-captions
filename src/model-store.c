/*
 * model-store.c - where downloaded models live, what licence they carry, and
 * whether a local copy matches the published digest.
 */

#include "model-store.h"

#include <windows.h>
#include <shlobj.h>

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
