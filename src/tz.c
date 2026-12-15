/* SPDX-License-Identifier: Apache-2.0 */
/*
 * POSIX TZ strings ("CET-1CEST,M3.5.0,M10.5.0/3") and local time from UTC.
 * Plain C with no Zephyr headers, so it builds and is tested on the host.
 *
 * Supported: std offset [dst [offset] [,start[/time],end[/time]]], names as
 * letters or <quoted>, offsets [+-]hh[:mm[:ss]], rules Mm.w.d, Jn and n.
 * Without a rule a dst name uses the US default (M3.2.0,M11.1.0).
 */
#include <errno.h>
#include <string.h>

#include "tz.h"

static const char *parse_name(const char *p)
{
	const char *s = p;

	if (*p == '<') {
		for (p++; *p && *p != '>'; p++) {
		}
		return *p == '>' && p - s >= 4 ? p + 1 : NULL;
	}
	while ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) {
		p++;
	}
	return p - s >= 3 ? p : NULL;
}

static const char *parse_num(const char *p, int max, int *out)
{
	int v = 0, n = 0;

	while (*p >= '0' && *p <= '9' && n < 3) {
		v = v * 10 + (*p++ - '0');
		n++;
	}
	if (!n || v > max) {
		return NULL;
	}
	*out = v;
	return p;
}

/* [+-]hh[:mm[:ss]] in seconds; hours up to `max_h`. */
static const char *parse_time(const char *p, int max_h, int32_t *out)
{
	int sign = 1, h, m = 0, s = 0;

	if (*p == '+' || *p == '-') {
		sign = *p++ == '-' ? -1 : 1;
	}
	p = parse_num(p, max_h, &h);
	if (p && *p == ':') {
		p = parse_num(p + 1, 59, &m);
		if (p && *p == ':') {
			p = parse_num(p + 1, 59, &s);
		}
	}
	if (!p) {
		return NULL;
	}
	*out = sign * (h * 3600 + m * 60 + s);
	return p;
}

static const char *parse_rule(const char *p, struct tz_rule *r)
{
	int v;

	r->time = 7200; /* 02:00 */
	if (*p == 'M') {
		int w, d;

		p = parse_num(p + 1, 12, &v);
		p = p && *p == '.' ? parse_num(p + 1, 5, &w) : NULL;
		p = p && *p == '.' ? parse_num(p + 1, 6, &d) : NULL;
		if (!p || v < 1 || w < 1) {
			return NULL;
		}
		r->kind = TZ_RULE_MONTH;
		r->month = (uint8_t)v;
		r->week = (uint8_t)w;
		r->wday = (uint8_t)d;
	} else if (*p == 'J') {
		p = parse_num(p + 1, 365, &v);
		if (!p || v < 1) {
			return NULL;
		}
		r->kind = TZ_RULE_JULIAN1;
		r->day = (uint16_t)v;
	} else {
		p = parse_num(p, 365, &v);
		if (!p) {
			return NULL;
		}
		r->kind = TZ_RULE_JULIAN0;
		r->day = (uint16_t)v;
	}
	if (p && *p == '/') {
		p = parse_time(p + 1, 167, &r->time);
	}
	return p;
}

static void copy_name(char *dst, const char *from, const char *to)
{
	size_t n;

	if (*from == '<') {
		from++;
		to--;
	}
	n = (size_t)(to - from) < 7 ? (size_t)(to - from) : 7;
	memcpy(dst, from, n);
	dst[n] = '\0';
}

int tz_parse(const char *s, struct tz *out)
{
	struct tz z = {0};
	const char *p = s ? parse_name(s) : NULL;

	if (!p) {
		return -EINVAL;
	}
	copy_name(z.std_name, s, p);
	if (!(p = parse_time(p, 24, &z.std_off))) {
		return -EINVAL;
	}
	z.std_off = -z.std_off; /* POSIX counts west of UTC */
	if (*p) {
		const char *name = p;

		p = parse_name(p);
		if (!p) {
			return -EINVAL;
		}
		copy_name(z.dst_name, name, p);
		z.has_dst = true;
		z.dst_off = z.std_off + 3600;
		if (*p && *p != ',') {
			int32_t off;

			p = parse_time(p, 24, &off);
			if (!p) {
				return -EINVAL;
			}
			z.dst_off = -off;
		}
		if (*p == ',') {
			p = parse_rule(p + 1, &z.start);
			p = p && *p == ',' ? parse_rule(p + 1, &z.end) : NULL;
		} else {
			z.start = (struct tz_rule){TZ_RULE_MONTH, 3, 2, 0, 0, 7200};
			z.end = (struct tz_rule){TZ_RULE_MONTH, 11, 1, 0, 0, 7200};
		}
		if (!p || *p) {
			return -EINVAL;
		}
	}
	*out = z;
	return 0;
}

/* Days since 1970-01-01 of a civil date (Howard Hinnant's algorithm). */
static int64_t days_from_civil(int64_t y, int m, int d)
{
	y -= m <= 2;
	int64_t era = (y >= 0 ? y : y - 399) / 400;
	int64_t yoe = y - era * 400;
	int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
	int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;

	return era * 146097 + doe - 719468;
}

static void civil_from_days(int64_t z, int64_t *y, int *m, int *d)
{
	z += 719468;
	int64_t era = (z >= 0 ? z : z - 146096) / 146097;
	int64_t doe = z - era * 146097;
	int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	int64_t mp = (5 * doy + 2) / 153;

	*d = (int)(doy - (153 * mp + 2) / 5 + 1);
	*m = (int)(mp < 10 ? mp + 3 : mp - 9);
	*y = yoe + era * 400 + (*m <= 2);
}

static bool leap(int64_t y)
{
	return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

static int64_t floor_div(int64_t a, int64_t b)
{
	return a / b - (a % b != 0 && (a < 0) != (b < 0));
}

/* Seconds since the epoch, in local wall time, when rule `r` fires in year `y`. */
static int64_t rule_local(const struct tz_rule *r, int64_t y)
{
	int64_t day;

	if (r->kind == TZ_RULE_MONTH) {
		int64_t first = days_from_civil(y, r->month, 1);
		int wday_first = (int)((first % 7 + 7 + 4) % 7); /* 1970-01-01 was a Thursday */
		int64_t d = first + (r->wday - wday_first + 7) % 7 + 7 * (r->week - 1);
		int dim = r->month == 12 ? 31
					 : (int)(days_from_civil(y, r->month + 1, 1) - first);

		while (d >= first + dim) { /* week 5 = the last one */
			d -= 7;
		}
		day = d;
	} else if (r->kind == TZ_RULE_JULIAN1) {
		/* 1-365, 29 February never counted */
		day = days_from_civil(y, 1, 1) + r->day - 1 + (leap(y) && r->day >= 60);
	} else {
		day = days_from_civil(y, 1, 1) + r->day; /* 0-365, leap day counted */
	}
	return day * 86400 + r->time;
}

int32_t tz_offset(const struct tz *z, int64_t utc, bool *is_dst)
{
	bool dst = false;

	if (z->has_dst) {
		int64_t y;
		int m, d;

		civil_from_days(floor_div(utc + z->std_off, 86400), &y, &m, &d);
		/* Start is given in standard time, end in daylight time. */
		int64_t start = rule_local(&z->start, y) - z->std_off;
		int64_t end = rule_local(&z->end, y) - z->dst_off;

		dst = start < end ? utc >= start && utc < end   /* northern */
				  : utc >= start || utc < end;  /* southern */
	}
	if (is_dst) {
		*is_dst = dst;
	}
	return dst ? z->dst_off : z->std_off;
}

void tz_civil(int64_t t, struct tz_tm *tm)
{
	int64_t days = floor_div(t, 86400);
	int64_t sod = t - days * 86400;

	civil_from_days(days, &tm->year, &tm->month, &tm->day);
	tm->hour = (int)(sod / 3600);
	tm->min = (int)(sod / 60 % 60);
	tm->sec = (int)(sod % 60);
	tm->wday = (int)((days % 7 + 7 + 4) % 7);
}
