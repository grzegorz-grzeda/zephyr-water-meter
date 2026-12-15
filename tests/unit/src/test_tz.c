/* SPDX-License-Identifier: Apache-2.0 */
/* tz.c against glibc's answers around every daylight-saving change (tz_vectors.h). */
#include <errno.h>
#include <string.h>
#include <zephyr/ztest.h>

#include "tz.h"

struct tz_vector {
	int zone;
	int64_t utc;
	int32_t off;
	int dst, year, month, day, hour, min, sec, wday;
};

#include "tz_vectors.h"

ZTEST(tz, test_matches_glibc)
{
	struct tz zones[ARRAY_SIZE(tz_zones)];

	for (size_t i = 0; i < ARRAY_SIZE(tz_zones); i++) {
		zassert_ok(tz_parse(tz_zones[i], &zones[i]), "%s", tz_zones[i]);
	}
	for (size_t i = 0; i < ARRAY_SIZE(tz_vectors); i++) {
		const struct tz_vector *v = &tz_vectors[i];
		bool dst;
		int32_t off = tz_offset(&zones[v->zone], v->utc, &dst);
		struct tz_tm m;

		tz_civil(v->utc + off, &m);
		zassert_true(off == v->off && dst == v->dst && m.year == v->year &&
				     m.month == v->month && m.day == v->day && m.hour == v->hour &&
				     m.min == v->min && m.sec == v->sec && m.wday == v->wday,
			     "%s at %lld: offset %d (want %d), dst %d (want %d), %lld-%02d-%02d %02d:%02d:%02d",
			     tz_zones[v->zone], (long long)v->utc, off, v->off, dst, v->dst,
			     (long long)m.year, m.month, m.day, m.hour, m.min, m.sec);
	}
}

ZTEST(tz, test_dst_without_rules_is_us)
{
	struct tz a, b;

	zassert_ok(tz_parse("ABC5DEF", &a));
	zassert_ok(tz_parse("ABC5DEF,M3.2.0,M11.1.0", &b));
	for (int64_t t = 1577836800; t < 1893456000; t += 1800) { /* 2020-2029 */
		bool da, db;

		zassert_equal(tz_offset(&a, t, &da), tz_offset(&b, t, &db), "at %lld",
			      (long long)t);
		zassert_equal(da, db);
	}
}

ZTEST(tz, test_rejects)
{
	static const char *const bad[] = {
		"", "C", "CET", "CET-1CEST,M3.5.0", "CET-1CEST,M13.5.0,M10.5.0",
		"CET-1CEST,M3.0.0,M10.5.0", "CET-1CEST,M3.5.7,M10.5.0", "CET-1x", "CET-25", "<+03",
		"CET-1CEST,M3.5.0,M10.5.0/3x",
	};
	struct tz z;

	for (size_t i = 0; i < ARRAY_SIZE(bad); i++) {
		zassert_equal(tz_parse(bad[i], &z), -EINVAL, "accepted '%s'", bad[i]);
	}
	zassert_equal(tz_parse(NULL, &z), -EINVAL);
}

ZTEST(tz, test_fields)
{
	struct tz z;

	zassert_ok(tz_parse("CET-1CEST,M3.5.0,M10.5.0/3", &z));
	zassert_str_equal(z.std_name, "CET");
	zassert_str_equal(z.dst_name, "CEST");
	zassert_equal(z.std_off, 3600);
	zassert_equal(z.dst_off, 7200);
	zassert_ok(tz_parse("<+0530>-5:30", &z));
	zassert_str_equal(z.std_name, "+0530");
	zassert_equal(z.std_off, 19800);
	zassert_false(z.has_dst);
}

ZTEST_SUITE(tz, NULL, NULL, NULL, NULL, NULL);
