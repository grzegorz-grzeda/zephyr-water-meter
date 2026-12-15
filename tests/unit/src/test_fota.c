/* SPDX-License-Identifier: Apache-2.0 */
/* FOTA: the image header check (no downgrades) and the image URL. */
#include <errno.h>
#include <string.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/ztest.h>

#include "fota_image.h"

static void header(uint8_t h[FOTA_IMG_HDR_LEN], uint32_t magic, uint8_t major, uint8_t minor,
		   uint16_t rev)
{
	memset(h, 0xa5, FOTA_IMG_HDR_LEN); /* load address, sizes, flags: not looked at */
	sys_put_le32(magic, h);
	h[20] = major;
	h[21] = minor;
	sys_put_le16(rev, &h[22]);
}

ZTEST(fota, test_header)
{
	const uint32_t running = FOTA_VERSION(0, 19, 1);
	uint8_t h[FOTA_IMG_HDR_LEN];
	uint32_t v;

	header(h, FOTA_IMG_MAGIC, 0, 20, 0);
	zassert_ok(fota_check_header(h, running, &v));
	zassert_equal(v, FOTA_VERSION(0, 20, 0));
	header(h, FOTA_IMG_MAGIC, 0, 19, 1);
	zassert_ok(fota_check_header(h, running, &v), "the same version re-installs");
	header(h, FOTA_IMG_MAGIC, 1, 0, 0);
	zassert_ok(fota_check_header(h, running, &v));
}

ZTEST(fota, test_older_refused)
{
	const uint32_t running = FOTA_VERSION(0, 19, 1);
	uint8_t h[FOTA_IMG_HDR_LEN];
	uint32_t v;

	header(h, FOTA_IMG_MAGIC, 0, 19, 0);
	zassert_equal(fota_check_header(h, running, &v), -EPERM);
	header(h, FOTA_IMG_MAGIC, 0, 18, 999);
	zassert_equal(fota_check_header(h, running, &v), -EPERM, "minor outranks revision");
	header(h, FOTA_IMG_MAGIC, 0, 9, 0);
	zassert_equal(fota_check_header(h, FOTA_VERSION(0, 10, 0), &v), -EPERM,
		      "compared as numbers, not text");
	zassert_equal(v, FOTA_VERSION(0, 9, 0));
}

ZTEST(fota, test_not_an_image)
{
	uint8_t h[FOTA_IMG_HDR_LEN];
	uint32_t v;

	header(h, 0x3db8f396, 9, 0, 0); /* magic in the wrong byte order */
	zassert_equal(fota_check_header(h, 0, &v), -EINVAL);
	memcpy(h, "<!DOCTYPE html><html><b", FOTA_IMG_HDR_LEN); /* an error page */
	zassert_equal(fota_check_header(h, 0, &v), -EINVAL);
}

static int url(const char *in, const char *host, const char *port, const char *path)
{
	static char buf[128];
	char *h, *po, *pa;
	int rc;

	strncpy(buf, in, sizeof(buf) - 2);
	rc = fota_parse_url(buf, &h, &po, &pa);
	if (rc || !host) {
		return rc;
	}
	zassert_str_equal(h, host, "%s", in);
	zassert_str_equal(po, port, "%s", in);
	zassert_str_equal(pa, path, "%s", in);
	return 0;
}

ZTEST(fota, test_url)
{
	zassert_ok(url("http://ha.home.arpa:8123/local/zled.bin", "ha.home.arpa", "8123",
		       "/local/zled.bin"));
	zassert_ok(url("http://10.0.20.2/a/b/c.bin", "10.0.20.2", "80", "/a/b/c.bin"));
	zassert_ok(url("http://host", "host", "80", "/"));
	zassert_ok(url("http://host:81", "host", "81", "/"));
	zassert_equal(url("https://host/x.bin", NULL, NULL, NULL), -EINVAL, "no TLS");
	zassert_equal(url("ftp://host/x.bin", NULL, NULL, NULL), -EINVAL);
	zassert_equal(url("http:///x.bin", NULL, NULL, NULL), -EINVAL, "no host");
	zassert_equal(url("", NULL, NULL, NULL), -EINVAL);
}

ZTEST_SUITE(fota, NULL, NULL, NULL, NULL, NULL);
