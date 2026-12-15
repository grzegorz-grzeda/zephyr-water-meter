/* SPDX-License-Identifier: Apache-2.0 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/settings/settings.h>

#include "app.h"

struct app_config app_cfg = {
	.mqtt_host = CONFIG_APP_MQTT_HOST,
	.mqtt_port = CONFIG_APP_MQTT_PORT,
	.topic_prefix = CONFIG_APP_MQTT_TOPIC_PREFIX,
	.discovery_prefix = CONFIG_APP_HA_DISCOVERY_PREFIX,
	.lpr_ul = CONFIG_APP_LPR_UL,
	.min_amp = CONFIG_APP_MIN_AMP,
	.fw_url = CONFIG_APP_FW_URL,
	.ntp_server = CONFIG_APP_NTP_SERVER,
	.tz = CONFIG_APP_TZ,
};

static char device_id[2 * 8 + 1];

const char *app_device_id(void)
{
	return device_id;
}

/* Values are strings, written with `settings write string app/<key> <value>`. */
static int read_str(size_t len, settings_read_cb read_cb, void *cb_arg, char *dst, size_t size)
{
	if (len >= size) {
		return -ENOMEM;
	}
	int rc = read_cb(cb_arg, dst, len);

	if (rc < 0) {
		return rc;
	}
	/* `settings write string` stores no terminating NUL. */
	dst[rc] = '\0';
	return 0;
}

static int app_set(const char *key, size_t len, settings_read_cb read_cb, void *cb_arg)
{
	char port[8]; /* short values: numbers */

	if (!strcmp(key, "host")) {
		return read_str(len, read_cb, cb_arg, app_cfg.mqtt_host, sizeof(app_cfg.mqtt_host));
	} else if (!strcmp(key, "port")) {
		int rc = read_str(len, read_cb, cb_arg, port, sizeof(port));

		if (rc == 0) {
			app_cfg.mqtt_port = (uint16_t)strtoul(port, NULL, 10);
		}
		return rc;
	} else if (!strcmp(key, "lpr")) {
		char v[12];
		int rc = read_str(len, read_cb, cb_arg, v, sizeof(v));
		unsigned long ul = rc == 0 ? strtoul(v, NULL, 10) : 0;

		if (ul >= 1 && ul <= 10000000) {
			app_cfg.lpr_ul = (uint32_t)ul;
		}
		return rc;
	} else if (!strcmp(key, "min_amp")) {
		int rc = read_str(len, read_cb, cb_arg, port, sizeof(port));

		if (rc == 0) {
			app_cfg.min_amp = (uint16_t)MIN(strtoul(port, NULL, 10), MIN_AMP_MAX);
		}
		return rc;
	} else if (!strcmp(key, "fw_url")) {
		return read_str(len, read_cb, cb_arg, app_cfg.fw_url, sizeof(app_cfg.fw_url));
	} else if (!strcmp(key, "ntp")) {
		return read_str(len, read_cb, cb_arg, app_cfg.ntp_server,
				sizeof(app_cfg.ntp_server));
	} else if (!strcmp(key, "tz")) {
		return read_str(len, read_cb, cb_arg, app_cfg.tz, sizeof(app_cfg.tz));
	} else if (!strcmp(key, "user")) {
		return read_str(len, read_cb, cb_arg, app_cfg.mqtt_user, sizeof(app_cfg.mqtt_user));
	} else if (!strcmp(key, "pass")) {
		return read_str(len, read_cb, cb_arg, app_cfg.mqtt_pass, sizeof(app_cfg.mqtt_pass));
	} else if (!strcmp(key, "admin")) {
		char pass[64];
		int rc = read_str(len, read_cb, cb_arg, pass, sizeof(pass));

		if (rc == 0) {
			web_set_admin(pass);
		}
		return rc;
	} else if (!strcmp(key, "api_token")) {
		char tok[33];
		int rc = read_str(len, read_cb, cb_arg, tok, sizeof(tok));

		if (rc == 0) {
			web_set_token(tok);
		}
		return rc;
	} else if (!strcmp(key, "prefix")) {
		return read_str(len, read_cb, cb_arg, app_cfg.topic_prefix,
				sizeof(app_cfg.topic_prefix));
	} else if (!strcmp(key, "discovery")) {
		return read_str(len, read_cb, cb_arg, app_cfg.discovery_prefix,
				sizeof(app_cfg.discovery_prefix));
	}
	return -ENOENT;
}

SETTINGS_STATIC_HANDLER_DEFINE(app, "app", NULL, app_set, NULL, NULL);

int app_config_save(const char *key, const char *val)
{
	char name[24];

	snprintf(name, sizeof(name), "app/%s", key);
	/* Stored like `settings write string`: the characters, no NUL. */
	return settings_save_one(name, val, strlen(val));
}

int app_config_init(void)
{
	uint8_t id[8];
	ssize_t n = hwinfo_get_device_id(id, sizeof(id));

	for (ssize_t i = 0; i < n; i++) {
		snprintf(&device_id[2 * i], 3, "%02x", id[i]);
	}
	return n > 0 ? 0 : -EIO;
}
