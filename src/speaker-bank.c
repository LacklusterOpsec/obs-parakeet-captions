/*
 * speaker-bank.c - named speaker centroids, matching and persistence.
 * See speaker-bank.h.
 */

#include "speaker-bank.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static float norm(const float *v, int dim)
{
	float sum = 0.0f;
	int i;

	for (i = 0; i < dim; ++i)
		sum += v[i] * v[i];
	return sqrtf(sum);
}

static void normalize(float *v, int dim)
{
	float n = norm(v, dim);
	int i;

	if (n <= 0.0f)
		return;
	for (i = 0; i < dim; ++i)
		v[i] /= n;
}

void pc_bank_init(pc_speaker_bank *bank)
{
	if (!bank)
		return;
	memset(bank, 0, sizeof(*bank));
}

void pc_bank_clear(pc_speaker_bank *bank)
{
	char family[sizeof(bank->family)];
	char identity[sizeof(bank->identity)];

	if (!bank)
		return;
	snprintf(family, sizeof(family), "%s", bank->family);
	snprintf(identity, sizeof(identity), "%s", bank->identity);
	memset(bank, 0, sizeof(*bank));
	snprintf(bank->family, sizeof(bank->family), "%s", family);
	snprintf(bank->identity, sizeof(bank->identity), "%s", identity);
}

int pc_bank_match(const pc_speaker_bank *bank, const float *emb, int dim, float *score)
{
	int best = -1;
	float best_score = -2.0f;
	int i, j;

	if (!bank || !emb || dim <= 0)
		return -1;
	if (bank->dim > 0 && dim != bank->dim)
		return -1;

	for (i = 0; i < bank->count; ++i) {
		const pc_speaker_entry *e = &bank->entries[i];
		float dot = 0.0f;

		if (e->dim != dim)
			continue;
		for (j = 0; j < dim; ++j)
			dot += e->centroid[j] * emb[j];
		if (dot > best_score) {
			best_score = dot;
			best = i;
		}
	}

	if (best >= 0 && score)
		*score = best_score;
	return best;
}

int pc_bank_enroll(pc_speaker_bank *bank, const float *emb, int dim, const char *name)
{
	pc_speaker_entry *e;

	if (!bank || !emb || dim <= 0 || dim > PC_SPEAKER_DIM_MAX)
		return -1;
	if (bank->count >= PC_SPEAKER_MAX)
		return -1;
	if (bank->dim == 0)
		bank->dim = dim;
	if (dim != bank->dim)
		return -1;

	e = &bank->entries[bank->count];
	memset(e, 0, sizeof(*e));
	memcpy(e->centroid, emb, (size_t)dim * sizeof(float));
	normalize(e->centroid, dim);
	e->dim = dim;
	e->samples = 1;
	e->last_score = 1.0f;
	snprintf(e->name, sizeof(e->name), "%s",
		 (name && *name) ? name : "");
	if (!e->name[0])
		snprintf(e->name, sizeof(e->name), "Speaker %d", bank->count + 1);

	bank->count++;
	return bank->count - 1;
}

static void update_centroid(pc_speaker_entry *e, const float *emb, int dim)
{
	int weight = e->samples < PC_SPEAKER_SAMPLE_CAP ? e->samples : PC_SPEAKER_SAMPLE_CAP;
	float fresh[PC_SPEAKER_DIM_MAX];
	int i;

	for (i = 0; i < dim; ++i)
		fresh[i] = (e->centroid[i] * (float)weight + emb[i]) / (float)(weight + 1);
	normalize(fresh, dim);
	memcpy(e->centroid, fresh, (size_t)dim * sizeof(float));

	if (e->samples < PC_SPEAKER_SAMPLE_CAP)
		e->samples++;
}

int pc_bank_identify(pc_speaker_bank *bank, const float *emb, int dim, float threshold,
		     float *score, int *created)
{
	float best_score = 0.0f;
	int index;

	if (created)
		*created = 0;
	index = pc_bank_match(bank, emb, dim, &best_score);
	if (index >= 0 && best_score >= threshold) {
		update_centroid(&bank->entries[index], emb, dim);
		bank->entries[index].last_score = best_score;
		if (score)
			*score = best_score;
		return index;
	}

	/* Below threshold: a new voice, unless the bank is full. */
	if (bank->count < PC_SPEAKER_MAX) {
		int added = pc_bank_enroll(bank, emb, dim, NULL);

		if (added >= 0) {
			if (created)
				*created = 1;
			if (score)
				*score = 0.0f;
			return added;
		}
	}

	if (index >= 0) {
		bank->entries[index].last_score = best_score;
		if (score)
			*score = best_score;
	}
	return index;
}

int pc_bank_rename(pc_speaker_bank *bank, int index, const char *name)
{
	if (!bank || index < 0 || index >= bank->count || !name || !*name)
		return -1;
	snprintf(bank->entries[index].name, sizeof(bank->entries[index].name), "%s", name);
	return 0;
}

int pc_bank_merge(pc_speaker_bank *bank, int source, int target)
{
	pc_speaker_entry *s, *t;
	float merged[PC_SPEAKER_DIM_MAX];
	int weight_s, weight_t;
	int i;

	if (!bank || source < 0 || target < 0 || source >= bank->count || target >= bank->count)
		return -1;
	if (source == target)
		return 0;

	s = &bank->entries[source];
	t = &bank->entries[target];
	if (s->dim != t->dim)
		return -1;

	weight_s = s->samples;
	weight_t = t->samples;
	for (i = 0; i < t->dim; ++i)
		merged[i] = (t->centroid[i] * (float)weight_t + s->centroid[i] * (float)weight_s) /
			    (float)(weight_s + weight_t);
	normalize(merged, t->dim);
	memcpy(t->centroid, merged, (size_t)t->dim * sizeof(float));

	t->samples += s->samples;
	if (t->samples > PC_SPEAKER_SAMPLE_CAP)
		t->samples = PC_SPEAKER_SAMPLE_CAP;
	if (s->last_score > t->last_score)
		t->last_score = s->last_score;

	/* Remove the source, keeping order stable for the UI. */
	for (i = source; i < bank->count - 1; ++i)
		bank->entries[i] = bank->entries[i + 1];
	bank->count--;
	return 0;
}

static void write_escaped(FILE *fp, const char *s)
{
	fputc('"', fp);
	for (; s && *s; ++s) {
		if (*s == '"' || *s == '\\')
			fputc('\\', fp);
		fputc(*s, fp);
	}
	fputc('"', fp);
}

int pc_bank_save(const pc_speaker_bank *bank, const char *path)
{
	FILE *fp;
	int i, j;

	if (!bank || !path || !*path)
		return -1;

	fp = fopen(path, "wb");
	if (!fp)
		return -1;

	fprintf(fp, "{\n  \"version\": 1,\n  \"family\": ");
	write_escaped(fp, bank->family);
	fprintf(fp, ",\n  \"identity\": ");
	write_escaped(fp, bank->identity);
	fprintf(fp, ",\n  \"dim\": %d,\n  \"speakers\": [", bank->dim);

	for (i = 0; i < bank->count; ++i) {
		const pc_speaker_entry *e = &bank->entries[i];

		fprintf(fp, "%s\n    {\"name\": ", i ? "," : "");
		write_escaped(fp, e->name);
		fprintf(fp, ", \"samples\": %d, \"last_score\": %.6g, \"centroid\": [",
			e->samples, e->last_score);
		for (j = 0; j < e->dim; ++j)
			fprintf(fp, "%s%.8g", j ? ", " : "", e->centroid[j]);
		fprintf(fp, "]}");
	}

	fprintf(fp, "\n  ]\n}\n");
	fclose(fp);
	return 0;
}

/* --- minimal JSON reading for the bank document ------------------------ */

static const char *skip_ws(const char *p)
{
	while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
		++p;
	return p;
}

static const char *read_string(const char *p, char *out, size_t len)
{
	size_t n = 0;

	p = skip_ws(p);
	if (*p != '"')
		return NULL;
	++p;
	while (*p && *p != '"') {
		char c = *p++;
		if (c == '\\' && *p)
			c = *p++;
		if (n + 1 < len)
			out[n++] = c;
	}
	if (out && len)
		out[n] = '\0';
	return *p == '"' ? p + 1 : NULL;
}

static const char *find_value(const char *p, const char *key)
{
	char pattern[64];
	size_t key_len;

	snprintf(pattern, sizeof(pattern), "\"%s\"", key);
	key_len = strlen(pattern);
	while ((p = strstr(p, pattern)) != NULL) {
		p += key_len;
		p = skip_ws(p);
		if (*p == ':')
			return skip_ws(p + 1);
	}
	return NULL;
}

static int read_floats(const char *p, float *out, int max)
{
	int count = 0;

	if (*p != '[')
		return 0;
	++p;
	while (*p && *p != ']') {
		char *end;
		double value;

		p = skip_ws(p);
		if (*p == ']')
			break;
		value = strtod(p, &end);
		if (end == p)
			break;
		if (count < max)
			out[count] = (float)value;
		count++;
		p = end;
		if (*p == ',')
			++p;
	}
	return count;
}

int pc_bank_load(pc_speaker_bank *bank, const char *path, const char *family,
		 const char *identity, char *err, size_t err_len)
{
	char *text = NULL;
	long size;
	FILE *fp;
	const char *p;
	const char *stored_family, *stored_identity;
	char fam[160] = {0}, id[96] = {0};
	int dim = 0;
	int warning = 0;

	if (!bank || !path)
		return -1;
	if (err && err_len)
		err[0] = '\0';

	fp = fopen(path, "rb");
	if (!fp)
		return -1; /* first run: nothing saved yet */

	fseek(fp, 0, SEEK_END);
	size = ftell(fp);
	fseek(fp, 0, SEEK_SET);
	if (size <= 0) {
		fclose(fp);
		return -1;
	}
	text = malloc((size_t)size + 1);
	if (!text) {
		fclose(fp);
		return -1;
	}
	if (fread(text, 1, (size_t)size, fp) != (size_t)size) {
		free(text);
		fclose(fp);
		return -1;
	}
	fclose(fp);
	text[size] = '\0';

	p = find_value(text, "family");
	stored_family = p;
	if (p)
		read_string(p, fam, sizeof(fam));
	p = find_value(text, "identity");
	stored_identity = p;
	if (p)
		read_string(p, id, sizeof(id));

	if (family && *family && fam[0] && strcmp(family, fam) != 0) {
		/* A different encoder: the embeddings are not comparable. */
		pc_bank_clear(bank);
		snprintf(bank->family, sizeof(bank->family), "%s", family);
		snprintf(bank->identity, sizeof(bank->identity), "%s", identity ? identity : "");
		if (err && err_len)
			snprintf(err, err_len, "encoder changed (was %s); speaker names reset", fam);
		free(text);
		return 1;
	}

	if (identity && *identity && id[0] && strcmp(identity, id) != 0) {
		warning = 1;
		if (err && err_len)
			snprintf(err, err_len, "encoder weights differ (%s); names kept", id);
	}

	pc_bank_clear(bank);
	snprintf(bank->family, sizeof(bank->family), "%s", family ? family : fam);
	snprintf(bank->identity, sizeof(bank->identity), "%s", identity ? identity : id);

	p = find_value(text, "dim");
	if (p)
		dim = (int)strtod(p, NULL);
	if (dim <= 0 || dim > PC_SPEAKER_DIM_MAX) {
		free(text);
		return -1;
	}
	bank->dim = dim;

	p = strstr(text, "\"speakers\"");
	p = p ? strchr(p, '[') : NULL;
	while (p && (p = strchr(p, '{')) != NULL) {
		const char *end = strchr(p, '}');
		const char *q;
		pc_speaker_entry *e;
		char name[PC_SPEAKER_NAME_LEN] = {0};
		int samples = 1;
		float last = 1.0f;
		int got;

		if (!end || bank->count >= PC_SPEAKER_MAX)
			break;

		q = find_value(p, "name");
		if (q)
			read_string(q, name, sizeof(name));
		q = find_value(p, "samples");
		if (q)
			samples = (int)strtod(q, NULL);
		q = find_value(p, "last_score");
		if (q)
			last = (float)strtod(q, NULL);
		q = find_value(p, "centroid");
		if (!q) {
			p = end + 1;
			continue;
		}

		e = &bank->entries[bank->count];
		memset(e, 0, sizeof(*e));
		got = read_floats(q, e->centroid, PC_SPEAKER_DIM_MAX);
		if (got != dim) {
			p = end + 1;
			continue;
		}
		normalize(e->centroid, dim);
		e->dim = dim;
		e->samples = samples > 0 ? samples : 1;
		e->last_score = last;
		snprintf(e->name, sizeof(e->name), "%s",
			 name[0] ? name : "");
		if (!e->name[0])
			snprintf(e->name, sizeof(e->name), "Speaker %d", bank->count + 1);
		bank->count++;
		p = end + 1;
	}

	(void)stored_family;
	(void)stored_identity;
	free(text);
	return warning ? 1 : 0;
}
