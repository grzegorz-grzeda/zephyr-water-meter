/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Revolution counter for a magnetometer next to a water meter's coupling
 * magnet. Pure logic, no kernel calls (unit-tested on native_sim).
 *
 * Each axis keeps an envelope (lowest and highest value) that relaxes slowly
 * towards the signal, so the centre follows a moved sensor or a changed
 * background field. The axis with the largest swing is counted; a Schmitt
 * trigger around its centre (hysteresis a quarter of the swing) counts one
 * Revolution per rising crossing. Below the minimum amplitude nothing counts.
 */
#ifndef COUNTER_H_
#define COUNTER_H_

#include <stdbool.h>
#include <stdint.h>

/* Envelope relaxes by 1/2^COUNTER_DECAY_SHIFT per sample: ~20 s at 200 Hz. */
#define COUNTER_DECAY_SHIFT 12
#define COUNTER_AXES 3

struct counter {
	int32_t lo[COUNTER_AXES], hi[COUNTER_AXES]; /* envelope, raw << 8 */
	uint8_t axis;                               /* axis being counted */
	bool high;                                  /* Schmitt trigger state */
	bool primed;                                /* first sample seen */
	uint32_t revs;                              /* Revolutions counted */
};

void counter_init(struct counter *c);

/* Feed one sample (raw x, y, z). `min_amp` in raw counts. Returns true when a
 * Revolution was completed by this sample. */
bool counter_feed(struct counter *c, const int16_t xyz[COUNTER_AXES], int32_t min_amp);

/* Swing (highest - lowest) of an axis, raw counts. */
int32_t counter_amplitude(const struct counter *c, int axis);

#endif
