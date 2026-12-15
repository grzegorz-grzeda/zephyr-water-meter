/* SPDX-License-Identifier: Apache-2.0 */
/* Form body and POST checks of the configuration page (see form.h). */
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zephyr/sys/util.h>

#include "form.h"

static int hexval(char c)
{
	return c >= '0' && c <= '9' ? c - '0' : (c | 0x20) >= 'a' && (c | 0x20) <= 'f'
				? (c | 0x20) - 'a' + 10 : -1;
}

/* Decode application/x-www-form-urlencoded in place. */
static void url_decode(char *s)
{
	char *d = s;

	for (; *s; s++) {
		if (*s == '+') {
			*d++ = ' ';
		} else if (*s == '%' && hexval(s[1]) >= 0 && hexval(s[2]) >= 0) {
			*d++ = (char)(hexval(s[1]) << 4 | hexval(s[2]));
			s += 2;
		} else {
			*d++ = *s;
		}
	}
	*d = '\0';
}

void form_parse(struct form *f, char *body)
{
	f->n = 0;
	for (char *tok = strtok(body, "&"); tok && f->n < FORM_MAX_FIELDS;
	     tok = strtok(NULL, "&")) {
		char *eq = strchr(tok, '=');

		if (!eq) {
			continue;
		}
		*eq = '\0';
		url_decode(tok);
		url_decode(eq + 1);
		f->f[f->n].key = tok;
		f->f[f->n].val = eq + 1;
		f->n++;
	}
}

const char *form_get(const struct form *f, const char *key)
{
	for (int i = 0; i < f->n; i++) {
		if (!strcmp(f->f[i].key, key)) {
			return f->f[i].val;
		}
	}
	return NULL;
}

bool form_num_ok(const char *s, uint32_t min, uint32_t max)
{
	char *end;
	unsigned long v;

	if (!s || !*s) {
		return false;
	}
	v = strtoul(s, &end, 10);
	return !*end && v >= min && v <= max;
}

bool form_equal(const char *a, const char *b)
{
	size_t la = strlen(a), lb = strlen(b);
	uint8_t diff = la != lb;

	for (size_t i = 0; i < la; i++) {
		diff |= (uint8_t)(a[i] ^ b[i % MAX(lb, 1)]);
	}
	return !diff;
}

bool form_same_origin(const char *host, const char *origin, const char *referer,
		      bool dropped)
{
	const char *from = origin ? origin : referer;
	size_t n;

	if (dropped) {
		return false;
	}
	if (!from) {
		return true;
	}
	if (!host || strncasecmp(from, "http://", 7)) {
		return false;
	}
	from += 7;
	n = strcspn(from, "/");
	return n == strlen(host) && !strncasecmp(from, host, n);
}

bool form_csrf_ok(const struct form *f, const char *token)
{
	const char *v = form_get(f, "csrf");

	return token && token[0] && v && form_equal(v, token);
}
