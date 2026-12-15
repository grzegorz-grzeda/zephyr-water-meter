/* SPDX-License-Identifier: Apache-2.0 */
/* The configuration page's POST: body parsing, numbers, CSRF and origin checks. */
#include <stdio.h>
#include <string.h>
#include <zephyr/ztest.h>

#include "form.h"

static struct form f;
static char body[1024];

static void parse(const char *s)
{
	strncpy(body, s, sizeof(body) - 1);
	form_parse(&f, body);
}

ZTEST(form, test_parse)
{
	parse("ssid=My+Wi-Fi&wpass=a%26b%3Dc%25&host=mqtt.home.arpa&empty=&noeq&port=1883");
	zassert_equal(f.n, 5, "the pair without '=' is skipped");
	zassert_str_equal(form_get(&f, "ssid"), "My Wi-Fi");
	zassert_str_equal(form_get(&f, "wpass"), "a&b=c%", "escapes decode after the split");
	zassert_str_equal(form_get(&f, "empty"), "");
	zassert_str_equal(form_get(&f, "port"), "1883");
	zassert_is_null(form_get(&f, "noeq"));
	zassert_is_null(form_get(&f, "missing"));
}

ZTEST(form, test_parse_odd_escapes)
{
	parse("a=%zz%4&b%5Fc=%41%62&a=second");
	zassert_str_equal(form_get(&f, "a"), "%zz%4", "broken escapes stay as typed");
	zassert_str_equal(form_get(&f, "b_c"), "Ab", "keys decode too");
	parse("");
	zassert_equal(f.n, 0);
	parse("&&&");
	zassert_equal(f.n, 0);
}

ZTEST(form, test_first_value_wins)
{
	parse("tz=CET-1CEST,M3.5.0,M10.5.0/3&tz=bogus");
	zassert_str_equal(form_get(&f, "tz"), "CET-1CEST,M3.5.0,M10.5.0/3");
}

ZTEST(form, test_field_limit)
{
	char *p = body;

	for (int i = 0; i < FORM_MAX_FIELDS + 5; i++) {
		p += sprintf(p, "%sk%d=%d", i ? "&" : "", i, i);
	}
	form_parse(&f, body);
	zassert_equal(f.n, FORM_MAX_FIELDS);
	zassert_str_equal(form_get(&f, "k39"), "39");
	zassert_is_null(form_get(&f, "k40"), "the rest is ignored, not overflowed");
}

/* A body ending in a newline (curl --data-binary @file, a hand-made POST) must
 * not slip a "\n" into a stored value: the number check refuses it. */
ZTEST(form, test_trailing_newline)
{
	parse("port=1883\n");
	zassert_str_equal(form_get(&f, "port"), "1883\n");
	zassert_false(form_num_ok(form_get(&f, "port"), 1, 65535));
	parse("max_bri=30\r\n");
	zassert_false(form_num_ok(form_get(&f, "max_bri"), 1, 100));
}

ZTEST(form, test_num_ok)
{
	zassert_true(form_num_ok("1", 1, 65535));
	zassert_true(form_num_ok("65535", 1, 65535));
	zassert_false(form_num_ok("0", 1, 65535));
	zassert_false(form_num_ok("65536", 1, 65535));
	zassert_false(form_num_ok("", 0, 1));
	zassert_false(form_num_ok(NULL, 0, 1));
	zassert_false(form_num_ok("12a", 0, 100));
	zassert_false(form_num_ok("1.5", 0, 100));
	zassert_false(form_num_ok("-1", 0, 100));
	zassert_false(form_num_ok("99999999999999999999", 0, 100));
}

ZTEST(form, test_equal)
{
	zassert_true(form_equal("secret-pass", "secret-pass"));
	zassert_false(form_equal("secret-pass", "secret-pasS"));
	zassert_false(form_equal("secret", "secret-pass"), "a prefix is not equal");
	zassert_false(form_equal("secret-pass", "secret"));
	zassert_false(form_equal("", "x"));
	zassert_false(form_equal("x", ""));
	zassert_true(form_equal("", ""));
}

ZTEST(form, test_csrf)
{
	static const char tok[] = "0123456789abcdef0123456789abcdef";

	parse("csrf=0123456789abcdef0123456789abcdef&act=token_new");
	zassert_true(form_csrf_ok(&f, tok));
	zassert_false(form_csrf_ok(&f, "fedcba9876543210fedcba9876543210"), "stale form");
	zassert_false(form_csrf_ok(&f, ""), "no token yet: nothing matches");
	zassert_false(form_csrf_ok(&f, NULL));
	parse("act=token_new");
	zassert_false(form_csrf_ok(&f, tok), "missing");
	parse("csrf=&act=token_new");
	zassert_false(form_csrf_ok(&f, tok), "empty");
}

ZTEST(form, test_same_origin)
{
	const char *h = "10.0.20.45";

	zassert_true(form_same_origin(h, NULL, NULL, false), "curl: no browser login to abuse");
	zassert_false(form_same_origin(h, NULL, NULL, true), "headers dropped: refuse");
	zassert_true(form_same_origin(h, "http://10.0.20.45", NULL, false));
	zassert_true(form_same_origin("ZLED-1.local", "http://zled-1.LOCAL", NULL, false));
	zassert_true(form_same_origin(h, NULL, "http://10.0.20.45/save#light", false));
	zassert_true(form_same_origin("10.0.20.45:8080", "http://10.0.20.45:8080", NULL, false));
	zassert_false(form_same_origin(h, "http://10.0.20.45.evil.example", NULL, false));
	zassert_false(form_same_origin(h, "http://10.0.20.4", NULL, false));
	zassert_false(form_same_origin(h, "http://evil.example", "http://10.0.20.45/", false),
		      "Origin wins over Referer");
	zassert_false(form_same_origin(h, "https://10.0.20.45", NULL, false));
	zassert_false(form_same_origin(h, "null", NULL, false), "sandboxed frame");
	zassert_false(form_same_origin(NULL, "http://10.0.20.45", NULL, false), "no Host");
}

ZTEST_SUITE(form, NULL, NULL, NULL, NULL, NULL);
