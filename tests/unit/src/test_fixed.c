/* SPDX-License-Identifier: Apache-2.0 */
/* Fixed-point text and volume math (fixed.c). */
#include <errno.h>
#include <zephyr/ztest.h>

#include "fixed.h"

ZTEST(fixed, test_parse)
{
	static const struct {
		const char *s;
		int dec;
		uint64_t v;
	} ok[] = {
		{"0", 4, 0},          {"305.6952", 4, 3056952}, {"305.69", 4, 3056900},
		{"3.", 2, 300},       {"12", 0, 12},            {"12.0", 0, 12},
		{"0.0001", 4, 1},     {"1.50000", 4, 15000},    {"007", 1, 70},
	};
	static const char *const bad[] = {"", ".", "-1", "+1", "1..5", "a", "1 ", "1e3",
					  "0.00015", "1,5"};
	uint64_t v;

	for (size_t i = 0; i < ARRAY_SIZE(ok); i++) {
		zassert_ok(fixed_parse(ok[i].s, ok[i].dec, UINT64_MAX, &v), "%s", ok[i].s);
		zassert_equal(v, ok[i].v, "%s", ok[i].s);
	}
	for (size_t i = 0; i < ARRAY_SIZE(bad); i++) {
		zassert_equal(fixed_parse(bad[i], 4, UINT64_MAX, &v), -EINVAL, "'%s'", bad[i]);
	}
	zassert_equal(fixed_parse(NULL, 4, 100, &v), -EINVAL);
	zassert_equal(fixed_parse("1.01", 2, 100, &v), -EINVAL, "over max");
	zassert_ok(fixed_parse("1", 2, 100, &v));
	zassert_equal(fixed_parse("99999999999999999999999", 0, UINT64_MAX, &v), -EINVAL);
}

ZTEST(fixed, test_format)
{
	char b[32];

	fixed_format(b, sizeof(b), 3056952, 4);
	zassert_str_equal(b, "305.6952");
	fixed_format(b, sizeof(b), 5, 4);
	zassert_str_equal(b, "0.0005");
	fixed_format(b, sizeof(b), 12, 0);
	zassert_str_equal(b, "12");
}

ZTEST(fixed, test_m3)
{
	char b[32];
	uint64_t ul;

	zassert_ok(meter_parse_m3("305.6952", &ul));
	zassert_equal(ul, 305695200000ULL);
	meter_format_m3(b, sizeof(b), ul);
	zassert_str_equal(b, "305.695200");
	meter_format_m3(b, sizeof(b), ul + 999); /* below 1 mL: not shown */
	zassert_str_equal(b, "305.695200");
	zassert_ok(meter_parse_m3("0", &ul));
	zassert_equal(ul, 0);
	zassert_equal(meter_parse_m3("1.0000001", &ul), -EINVAL);
	zassert_equal(meter_parse_m3("-1", &ul), -EINVAL);
}

ZTEST(fixed, test_lpr)
{
	char b[32];
	uint32_t ul;

	zassert_ok(meter_parse_lpr("0.1", &ul));
	zassert_equal(ul, 100000);
	meter_format_lpr(b, sizeof(b), ul);
	zassert_str_equal(b, "0.100000");
	zassert_ok(meter_parse_lpr("0.000001", &ul));
	zassert_equal(ul, 1);
	zassert_ok(meter_parse_lpr("10", &ul));
	zassert_equal(meter_parse_lpr("0", &ul), -EINVAL, "zero litres per Revolution");
	zassert_equal(meter_parse_lpr("10.000001", &ul), -EINVAL);
}

ZTEST(fixed, test_flow)
{
	/* 10 Revolutions of 0.1 L in 10 s = 1 L / 10 s = 6 L/min */
	zassert_equal(meter_flow_ml_min(10, 100000, 10000), 6000);
	zassert_equal(meter_flow_ml_min(0, 100000, 10000), 0);
	zassert_equal(meter_flow_ml_min(10, 100000, 0), 0);
	/* full Q3 4 m³/h ≈ 66.7 L/min */
	zassert_equal(meter_flow_ml_min(6667, 100000, 600000), 66670);
}

ZTEST(fixed, test_calibrate)
{
	/* 10 L over 200 Revolutions = 0.05 L each */
	zassert_equal(meter_calibrate(10 * UL_PER_L, 200), 50000);
	zassert_equal(meter_calibrate(10 * UL_PER_L, 3), 3333333, "rounded");
	zassert_equal(meter_calibrate(10 * UL_PER_L, 0), 0);
	zassert_equal(meter_calibrate(100 * UL_PER_L, 1), 0, "over 10 L each");
	zassert_equal(meter_calibrate(0, 5), 0);
}

ZTEST_SUITE(fixed, NULL, NULL, NULL, NULL, NULL);
