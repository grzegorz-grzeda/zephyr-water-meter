/* SPDX-License-Identifier: Apache-2.0 */
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>

#include "fixed.h"

#define LPR_MAX_UL (10 * UL_PER_L)

int fixed_parse(const char *s, int decimals, uint64_t max, uint64_t *out)
{
	uint64_t v = 0;
	int frac = -1; /* digits after the point, -1 = no point yet */
	bool digit = false;

	if (!s || decimals < 0 || decimals > 9) {
		return -EINVAL;
	}
	for (; *s; s++) {
		if (*s == '.' && frac < 0) {
			frac = 0;
			continue;
		}
		if (*s < '0' || *s > '9') {
			return -EINVAL;
		}
		if (frac >= 0 && ++frac > decimals) {
			if (*s != '0') {
				return -EINVAL; /* more precision than kept */
			}
			continue;
		}
		if (v > (UINT64_MAX - 9) / 10) {
			return -EINVAL;
		}
		v = v * 10 + (uint64_t)(*s - '0');
		digit = true;
	}
	if (!digit) {
		return -EINVAL;
	}
	for (int i = frac < 0 ? 0 : (frac > decimals ? decimals : frac); i < decimals; i++) {
		if (v > UINT64_MAX / 10) {
			return -EINVAL;
		}
		v *= 10;
	}
	if (v > max) {
		return -EINVAL;
	}
	*out = v;
	return 0;
}

int fixed_format(char *buf, size_t size, uint64_t v, int decimals)
{
	uint64_t div = 1;

	for (int i = 0; i < decimals; i++) {
		div *= 10;
	}
	if (decimals == 0) {
		return snprintf(buf, size, "%llu", (unsigned long long)v);
	}
	return snprintf(buf, size, "%llu.%0*llu", (unsigned long long)(v / div), decimals,
			(unsigned long long)(v % div));
}

int meter_parse_m3(const char *s, uint64_t *ul)
{
	uint64_t ml;
	/* 10^8 m³: far above any household meter, safe in µL. */
	int rc = fixed_parse(s, 6, 100000000ULL * 1000000ULL, &ml);

	if (rc == 0) {
		*ul = ml * 1000;
	}
	return rc;
}

int meter_format_m3(char *buf, size_t size, uint64_t ul)
{
	return fixed_format(buf, size, ul / 1000, 6);
}

int meter_parse_lpr(const char *s, uint32_t *ul)
{
	uint64_t v;
	int rc = fixed_parse(s, 6, LPR_MAX_UL, &v);

	if (rc == 0 && v == 0) {
		rc = -EINVAL;
	}
	if (rc == 0) {
		*ul = (uint32_t)v;
	}
	return rc;
}

int meter_format_lpr(char *buf, size_t size, uint32_t ul)
{
	return fixed_format(buf, size, ul, 6);
}

uint32_t meter_flow_ml_min(uint32_t revs, uint32_t ul_per_rev, uint32_t ms)
{
	if (ms == 0) {
		return 0;
	}
	/* µL × 60000 ms/min / ms / 1000 µL/mL */
	uint64_t v = (uint64_t)revs * ul_per_rev * 60ULL / ms;

	return v > UINT32_MAX ? UINT32_MAX : (uint32_t)v;
}

uint32_t meter_calibrate(uint64_t litres_ul, uint32_t revs)
{
	if (revs == 0) {
		return 0;
	}
	uint64_t v = (litres_ul + revs / 2) / revs;

	return v >= 1 && v <= LPR_MAX_UL ? (uint32_t)v : 0;
}
