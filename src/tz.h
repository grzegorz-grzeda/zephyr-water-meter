/* SPDX-License-Identifier: Apache-2.0 */
/* POSIX TZ strings and civil time (tz.c); no Zephyr dependencies. */
#ifndef TZ_H_
#define TZ_H_

#include <stdbool.h>
#include <stdint.h>

enum tz_rule_kind {
	TZ_RULE_MONTH,   /* Mm.w.d: day d (0 = Sunday) of week w (5 = last) of month m */
	TZ_RULE_JULIAN1, /* Jn: day 1-365, 29 February not counted */
	TZ_RULE_JULIAN0, /* n: day 0-365, 29 February counted */
};

struct tz_rule {
	uint8_t kind, month, week, wday;
	uint16_t day;
	int32_t time; /* seconds after local midnight, may exceed a day */
};

struct tz {
	int32_t std_off, dst_off; /* seconds east of UTC */
	bool has_dst;
	struct tz_rule start, end;
	char std_name[8], dst_name[8]; /* "CET", "CEST"; <quotes> dropped, cut to 7 */
};

struct tz_tm {
	int64_t year;
	int month, day, hour, min, sec;
	int wday; /* 0 = Sunday */
};

/* 0, or -EINVAL for anything not understood. */
int tz_parse(const char *s, struct tz *out);
/* Seconds to add to `utc` (Unix time) for local time; `is_dst` may be NULL. */
int32_t tz_offset(const struct tz *z, int64_t utc, bool *is_dst);
/* Calendar fields of a Unix time (already shifted to local, if wanted). */
void tz_civil(int64_t t, struct tz_tm *tm);

#endif
