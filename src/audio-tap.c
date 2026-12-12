#include "audio-tap.h"

#include <string.h>

void pc_downmix(float *dst, float *const *planes, int channels, size_t frames)
{
	int c, present = 0;
	size_t i;

	if (!dst || !planes || channels <= 0 || frames == 0)
		return;

	for (c = 0; c < channels; ++c) {
		if (planes[c])
			present++;
	}

	if (present == 0) {
		memset(dst, 0, frames * sizeof(float));
		return;
	}

	if (present == 1) {
		for (c = 0; c < channels; ++c) {
			if (planes[c]) {
				memcpy(dst, planes[c], frames * sizeof(float));
				break;
			}
		}
		return;
	}

	for (i = 0; i < frames; ++i)
		dst[i] = 0.0f;

	for (c = 0; c < channels; ++c) {
		const float *plane = planes[c];
		if (!plane)
			continue;
		for (i = 0; i < frames; ++i)
			dst[i] += plane[i];
	}

	for (i = 0; i < frames; ++i)
		dst[i] /= (float)present;
}
