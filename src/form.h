/* SPDX-License-Identifier: Apache-2.0 */
/*
 * The configuration page's form body and the checks on a POST (web.c). No
 * kernel calls, so the unit tests build it.
 */
#ifndef FORM_H_
#define FORM_H_

#include <stdbool.h>
#include <stdint.h>

#define FORM_MAX_FIELDS 40

struct form {
	struct {
		const char *key;
		char *val;
	} f[FORM_MAX_FIELDS];
	int n;
};

/* Split an application/x-www-form-urlencoded body in place ("a=1&b=x+y").
 * Pairs without '=' are skipped; past FORM_MAX_FIELDS the rest is ignored. */
void form_parse(struct form *f, char *body);
/* The first value of `key`, or NULL. */
const char *form_get(const struct form *f, const char *key);
/* A decimal number in min..max, nothing else around it. */
bool form_num_ok(const char *s, uint32_t min, uint32_t max);
/* Equal strings, in a time that does not depend on where they differ. */
bool form_equal(const char *a, const char *b);
/*
 * A browser's POST names the page it came from (Origin, else Referer): it
 * must be http://<host>/... of this device as the browser addressed it.
 * Neither header (curl): true. Headers dropped for length: false.
 */
bool form_same_origin(const char *host, const char *origin, const char *referer,
		      bool dropped);
/* The form carries this boot's CSRF token. An empty token never matches. */
bool form_csrf_ok(const struct form *f, const char *token);

#endif
