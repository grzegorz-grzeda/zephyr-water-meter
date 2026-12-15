/* SPDX-License-Identifier: Apache-2.0 */
/*
 * FOTA over HTTP: download a signed image into slot 1, mark it for a test
 * boot and reboot. MCUboot checks the signature and swaps; health.c confirms
 * the new image once it reaches the broker, or MCUboot reverts.
 *
 * Started by Home Assistant's Install button (MQTT) or `fota [url]` in the
 * shell. The default URL is app/fw_url: plain HTTP on the LAN (HA serves
 * /config/www as /local/), so the device needs no TLS or CA certificates.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/app_version.h>
#include <zephyr/dfu/flash_img.h>
#include <zephyr/dfu/mcuboot.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/http/client.h>
#include <zephyr/net/socket.h>
#include <zephyr/shell/shell.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/task_wdt/task_wdt.h>

#include "app.h"
#include "fota_image.h"

LOG_MODULE_REGISTER(fota, LOG_LEVEL_INF);

#define TIMEOUT_MS 20000 /* per receive; a stalled download fails */
#define WDT_MS     60000

static K_SEM_DEFINE(go, 0, 1);
static atomic_t busy;
static char url[sizeof(app_cfg.fw_url) + 1]; /* +1: fota_parse_url inserts a NUL */
static struct flash_img_context img;
static uint8_t recv_buf[1024];
static int wdt_ch = -1;

struct dl {
	size_t total, done;
	int last_pct;
	int err;
	uint8_t hdr[FOTA_IMG_HDR_LEN];
	size_t hdr_len;
};

static int check_header(const uint8_t *h)
{
	uint32_t ver;
	int rc = fota_check_header(
		h, FOTA_VERSION(APP_VERSION_MAJOR, APP_VERSION_MINOR, APP_PATCHLEVEL), &ver);

	if (rc == -EINVAL) {
		LOG_ERR("not an MCUboot image");
	} else {
		LOG_INF("image version %u.%u.%u", ver >> 24, (ver >> 16) & 0xff, ver & 0xffff);
	}
	if (rc == -EPERM) {
		LOG_ERR("older than the running %s: no downgrades", APP_VERSION_STRING);
	}
	return rc;
}

static int on_response(struct http_response *rsp, enum http_final_call final, void *user)
{
	struct dl *d = user;

	task_wdt_feed(wdt_ch);
	if (rsp->http_status_code && rsp->http_status_code != 200) {
		LOG_ERR("HTTP %u", rsp->http_status_code);
		d->err = -EIO;
		return -EIO;
	}
	if (!d->total && rsp->content_length) {
		d->total = rsp->content_length;
		LOG_INF("downloading %zu bytes", d->total);
	}
	if (rsp->body_frag_start && rsp->body_frag_len && d->hdr_len < FOTA_IMG_HDR_LEN) {
		size_t n = MIN(FOTA_IMG_HDR_LEN - d->hdr_len, rsp->body_frag_len);

		memcpy(&d->hdr[d->hdr_len], rsp->body_frag_start, n);
		d->hdr_len += n;
		if (d->hdr_len == FOTA_IMG_HDR_LEN) {
			d->err = check_header(d->hdr);
			if (d->err) {
				return d->err;
			}
		}
	}
	if (rsp->body_frag_start && rsp->body_frag_len) {
		int rc = flash_img_buffered_write(&img, rsp->body_frag_start,
						  rsp->body_frag_len, false);

		if (rc) {
			LOG_ERR("flash write: %d", rc);
			d->err = rc;
			return rc;
		}
		d->done += rsp->body_frag_len;
	}
	int pct = d->total ? (int)(d->done * 100 / d->total) : 0;

	if (pct >= d->last_pct + 5) {
		d->last_pct = pct;
		mqtt_ha_fota_progress(pct);
	}
	return 0;
}

static int download(void)
{
	char *host, *port, *path;
	struct zsock_addrinfo hints = {.ai_family = NET_AF_INET, .ai_socktype = NET_SOCK_STREAM};
	struct zsock_addrinfo *res;
	struct dl d = {0};
	int sock, rc;

	rc = fota_parse_url(url, &host, &port, &path);
	if (rc) {
		LOG_ERR("bad URL (http://host[:port]/path)");
		return rc;
	}
	rc = zsock_getaddrinfo(host, port, &hints, &res);
	if (rc) {
		LOG_ERR("can't resolve %s: %d", host, rc);
		return -EHOSTUNREACH;
	}
	sock = zsock_socket(res->ai_family, res->ai_socktype, res->ai_protocol);
	rc = sock < 0 ? -errno : zsock_connect(sock, res->ai_addr, res->ai_addrlen);
	zsock_freeaddrinfo(res);
	if (rc < 0) {
		LOG_ERR("connect %s:%s: %d", host, port, rc);
		goto out;
	}
	rc = flash_img_init(&img);
	if (rc) {
		LOG_ERR("slot 1: %d", rc);
		goto out;
	}

	struct http_request req = {
		.method = HTTP_GET,
		.url = path,
		.host = host,
		.protocol = "HTTP/1.1",
		.response = on_response,
		.recv_buf = recv_buf,
		.recv_buf_len = sizeof(recv_buf),
	};

	LOG_INF("GET http://%s:%s%s", host, port, path);
	rc = http_client_req(sock, &req, TIMEOUT_MS, &d);
	if (rc >= 0 && d.err) {
		rc = d.err;
	}
	if (rc >= 0 && (d.done == 0 || (d.total && d.done != d.total))) {
		LOG_ERR("incomplete: %zu of %zu bytes", d.done, d.total);
		rc = -EIO;
	}
	rc = rc < 0 ? rc : flash_img_buffered_write(&img, NULL, 0, true);
	if (rc == 0) {
		LOG_INF("downloaded %zu bytes", d.done);
	}
out:
	if (sock >= 0) {
		zsock_close(sock);
	}
	return rc < 0 ? rc : 0;
}

static void fota_thread(void)
{
	wdt_ch = health_wdt_add(WDT_MS, "fota");
	for (;;) {
		task_wdt_feed(wdt_ch);
		if (k_sem_take(&go, K_SECONDS(30))) {
			continue;
		}
		mqtt_ha_fota_progress(0);
		int rc = download();

		if (rc == 0) {
			rc = boot_request_upgrade(BOOT_UPGRADE_TEST);
		}
		if (rc == 0) {
			mqtt_ha_fota_progress(100);
			app_reboot("new image downloaded"); /* MQTT sends 100 %, then offline */
		}
		LOG_ERR("FOTA failed: %d", rc);
		mqtt_ha_fota_progress(-1);
		atomic_clear(&busy);
	}
}

K_THREAD_DEFINE(fota_tid, 3072, fota_thread, NULL, NULL, NULL, 8, 0, 0);

int fota_start(const char *from)
{
	if (!atomic_cas(&busy, 0, 1)) {
		return -EBUSY;
	}
	strncpy(url, from && from[0] ? from : app_cfg.fw_url, sizeof(url) - 1);
	url[sizeof(url) - 1] = '\0';
	k_sem_give(&go);
	return 0;
}

/* Shell: fota [url] | fota url [new default] */
static int cmd_fota(const struct shell *sh, size_t argc, char **argv)
{
	if (argc >= 2 && !strcmp(argv[1], "url")) {
		if (argc == 3) {
			strncpy(app_cfg.fw_url, argv[2], sizeof(app_cfg.fw_url) - 1);
			int rc = app_config_save("fw_url", app_cfg.fw_url);

			if (rc) {
				shell_error(sh, "failed: %d", rc);
				return rc;
			}
		}
		shell_print(sh, "%s", app_cfg.fw_url);
		return 0;
	}
	int rc = fota_start(argc == 2 ? argv[1] : NULL);

	if (rc) {
		shell_error(sh, "busy");
		return rc;
	}
	shell_print(sh, "started; watch the log");
	return 0;
}

SHELL_CMD_ARG_REGISTER(fota, NULL,
		       "HTTP update: fota [http://...] | fota url [new default URL]",
		       cmd_fota, 1, 2);
