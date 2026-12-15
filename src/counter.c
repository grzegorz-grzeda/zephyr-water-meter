/* SPDX-License-Identifier: Apache-2.0 */
#include <string.h>

#include "counter.h"

void counter_init(struct counter *c)
{
	memset(c, 0, sizeof(*c));
}

static void track(int32_t *lo, int32_t *hi, int32_t v)
{
	if (v < *lo) {
		*lo = v;
	} else {
		*lo += (v - *lo) >> COUNTER_DECAY_SHIFT;
	}
	if (v > *hi) {
		*hi = v;
	} else {
		*hi -= (*hi - v) >> COUNTER_DECAY_SHIFT;
	}
}

int32_t counter_amplitude(const struct counter *c, int axis)
{
	return (c->hi[axis] - c->lo[axis]) >> 8;
}

bool counter_feed(struct counter *c, const int16_t xyz[COUNTER_AXES], int32_t min_amp)
{
	int32_t v[COUNTER_AXES];

	for (int i = 0; i < COUNTER_AXES; i++) {
		v[i] = (int32_t)xyz[i] * 256;
		if (!c->primed) {
			c->lo[i] = c->hi[i] = v[i];
		} else {
			track(&c->lo[i], &c->hi[i], v[i]);
		}
	}
	c->primed = true;

	/* Count on the axis with the largest swing; switch only when another one
	 * is clearly larger (1.5x), so noise does not flip it back and forth. */
	int best = c->axis;

	for (int i = 0; i < COUNTER_AXES; i++) {
		if (c->hi[i] - c->lo[i] > c->hi[best] - c->lo[best]) {
			best = i;
		}
	}
	int32_t amp = c->hi[c->axis] - c->lo[c->axis];
	int32_t centre;

	if (best != c->axis && (int64_t)(c->hi[best] - c->lo[best]) * 2 > (int64_t)amp * 3) {
		c->axis = (uint8_t)best;
		amp = c->hi[best] - c->lo[best];
		centre = c->lo[best] + amp / 2;
		c->high = v[best] > centre; /* no count from the switch itself */
		return false;
	}
	centre = c->lo[c->axis] + amp / 2;
	int32_t x = v[c->axis];

	if (amp < min_amp * 256) {
		c->high = x > centre; /* follow quietly: no count when it starts */
		return false;
	}
	int32_t hyst = amp / 4;

	if (!c->high && x > centre + hyst) {
		c->high = true;
		c->revs++;
		return true;
	}
	if (c->high && x < centre - hyst) {
		c->high = false;
	}
	return false;
}
