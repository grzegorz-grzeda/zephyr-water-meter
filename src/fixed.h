/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Fixed-point numbers as text, and the meter's volume math. Pure logic, no
 * kernel calls (unit-tested on native_sim).
 *
 * Volumes are kept in microlitres (µL): the meter reading in m³ is µL / 1e9,
 * litres per Revolution are µL / 1e6.
 */
#ifndef FIXED_H_
#define FIXED_H_

#include <stddef.h>
#include <stdint.h>

#define UL_PER_L  1000000ULL
#define UL_PER_M3 1000000000ULL

/* "305.6952" with up to `decimals` digits after the point → 3056952 (decimals
 * 4) scaled to `decimals`; no sign, no exponent, at most `max`. HA sends
 * "12" or "12.0". 0 or -EINVAL. */
int fixed_parse(const char *s, int decimals, uint64_t max, uint64_t *out);

/* `v` with `decimals` digits after the point: 3056952, 4 → "305.6952". */
int fixed_format(char *buf, size_t size, uint64_t v, int decimals);

/* Meter reading: m³ with up to 6 decimals (1 mL) ↔ µL. */
int meter_parse_m3(const char *s, uint64_t *ul);
int meter_format_m3(char *buf, size_t size, uint64_t ul); /* 6 decimals */

/* Litres per Revolution: up to 6 decimals ↔ µL, 1 µL .. 10 L. */
int meter_parse_lpr(const char *s, uint32_t *ul);
int meter_format_lpr(char *buf, size_t size, uint32_t ul);

/* Flow in mL/min from `revs` Revolutions over `ms`; 0 when ms is 0. */
uint32_t meter_flow_ml_min(uint32_t revs, uint32_t ul_per_rev, uint32_t ms);

/* Litres per Revolution from a calibration: `litres_ul` drawn over `revs`.
 * 0 when revs is 0 or the result is outside 1 µL .. 10 L. */
uint32_t meter_calibrate(uint64_t litres_ul, uint32_t revs);

#endif
