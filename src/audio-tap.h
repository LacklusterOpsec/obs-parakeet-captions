#pragma once

#include <stddef.h>

/*
 * Downmix planar float audio to one channel.
 *
 * `planes` may be shorter than `channels` effective entries in the caller's
 * mind, so NULL planes contribute silence instead of being dereferenced. This is
 * the same class of bug that crashed OBS through the old VST tap: never index a
 * plane the host did not provide.
 */
void pc_downmix(float *dst, float *const *planes, int channels, size_t frames);
