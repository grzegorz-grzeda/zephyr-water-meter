/* SPDX-License-Identifier: Apache-2.0 */
/* Revolution counting from magnetometer samples (counter.c). */
#include <zephyr/ztest.h>

#include "counter.h"

#define MIN_AMP 300

static uint32_t seed = 12345;

/* Deterministic noise in -n..n. */
static int16_t noise(int n)
{
	if (n == 0) {
		return 0;
	}
	seed = seed * 1103515245u + 12345u;
	return (int16_t)((int)((seed >> 16) % (uint32_t)(2 * n + 1)) - n);
}

/* Triangle wave: `period` samples, swing -amp..+amp around `offset`. */
static int16_t tri(uint32_t i, uint32_t period, int amp, int offset)
{
	uint32_t p = i % period;
	int32_t q = (int32_t)period / 4;
	int32_t v;

	if ((int32_t)p < q) {
		v = (int32_t)p * amp / q;
	} else if ((int32_t)p < 3 * q) {
		v = amp - ((int32_t)p - q) * amp / q;
	} else {
		v = -amp + ((int32_t)p - 3 * q) * amp / q;
	}
	return (int16_t)(offset + v);
}

/* `periods` rotations on axis `ax`, the other axes still with their offsets. */
static uint32_t spin(struct counter *c, int ax, uint32_t periods, uint32_t period, int amp,
		     int n)
{
	static const int16_t base[3] = {5000, -3000, 800};
	uint32_t before = c->revs;

	for (uint32_t i = 0; i < periods * period; i++) {
		int16_t s[3] = {base[0] + noise(n), base[1] + noise(n), base[2] + noise(n)};

		s[ax] = tri(i, period, amp, base[ax]) + noise(n);
		counter_feed(c, s, MIN_AMP);
	}
	return c->revs - before;
}

static void idle(struct counter *c, uint32_t samples, int n)
{
	for (uint32_t i = 0; i < samples; i++) {
		int16_t s[3] = {5000 + noise(n), -3000 + noise(n), 800 + noise(n)};

		counter_feed(c, s, MIN_AMP);
	}
}

ZTEST(counter, test_counts_rotations)
{
	struct counter c;

	counter_init(&c);
	uint32_t n = spin(&c, 0, 100, 40, 2000, 0);

	zassert_between_inclusive(n, 99, 100, "counted %u", n);
	zassert_equal(c.axis, 0);
}

ZTEST(counter, test_noise_alone_counts_nothing)
{
	struct counter c;

	counter_init(&c);
	idle(&c, 100000, 40);
	zassert_equal(c.revs, 0);
}

ZTEST(counter, test_noisy_rotation_no_double_counts)
{
	struct counter c;

	counter_init(&c);
	uint32_t n = spin(&c, 0, 200, 40, 2000, 200);

	zassert_between_inclusive(n, 198, 200, "counted %u", n);
}

ZTEST(counter, test_other_axis)
{
	struct counter c;

	counter_init(&c);
	uint32_t n = spin(&c, 1, 100, 40, 1500, 20);

	zassert_equal(c.axis, 1);
	zassert_between_inclusive(n, 98, 100, "counted %u", n);
}

ZTEST(counter, test_fast_four_samples_per_revolution)
{
	struct counter c;

	counter_init(&c);
	uint32_t n = spin(&c, 2, 500, 4, 2000, 0);

	zassert_between_inclusive(n, 499, 500, "counted %u", n);
}

ZTEST(counter, test_slow_trickle)
{
	struct counter c;

	counter_init(&c);
	/* 10 s per Revolution at 200 Hz */
	uint32_t n = spin(&c, 0, 20, 2000, 2000, 20);

	zassert_between_inclusive(n, 19, 20, "counted %u", n);
}

ZTEST(counter, test_stop_and_start)
{
	struct counter c;

	counter_init(&c);
	uint32_t a = spin(&c, 0, 50, 40, 2000, 20);

	idle(&c, 60000, 20); /* 5 min without water */
	uint32_t idle_revs = c.revs;
	uint32_t b = spin(&c, 0, 50, 40, 2000, 20);

	zassert_equal(idle_revs, a, "nothing counted while idle");
	zassert_between_inclusive(a + b, 98, 100, "counted %u", a + b);
}

ZTEST(counter, test_weak_signal_below_minimum)
{
	struct counter c;

	counter_init(&c);
	uint32_t n = spin(&c, 0, 100, 40, MIN_AMP / 4, 0);

	zassert_equal(n, 0, "swing below the minimum must not count");
	zassert_true(counter_amplitude(&c, 0) < MIN_AMP);
}

ZTEST(counter, test_amplitude)
{
	struct counter c;

	counter_init(&c);
	spin(&c, 0, 10, 40, 2000, 0);
	zassert_between_inclusive(counter_amplitude(&c, 0), 3900, 4000);
	zassert_equal(counter_amplitude(&c, 1), 0);
}

ZTEST_SUITE(counter, NULL, NULL, NULL, NULL, NULL);
