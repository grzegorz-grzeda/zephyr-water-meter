/* SPDX-License-Identifier: Apache-2.0 */
/*
 * SMP (MCUmgr) hooks. `os reset` tells Home Assistant first (app_reboot's
 * offline), then lets MCUmgr reset.
 *
 * Settings over SMP (MCUmgr settings group), for a board without USB: write
 * only, and only keys that hold no secret and cannot lock the owner out. Each
 * write is stored at once; it applies at the next boot (`smpmgr os reset`).
 * Reads, deletes, loads, saves and commits are refused, so no password, token
 * or Wi-Fi network leaves the device. SMP is unauthenticated: anyone on the
 * LAN who can reach it can already upload an image (ISSUE-0005).
 */
#include <stdlib.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/init.h>
#include <zephyr/logging/log.h>
#include <zephyr/logging/log_ctrl.h>
#include <zephyr/mgmt/mcumgr/mgmt/callbacks.h>
#include <zephyr/mgmt/mcumgr/mgmt/mgmt_defines.h>
#include <zephyr/mgmt/mcumgr/grp/settings_mgmt/settings_mgmt_callbacks.h>
#include <zephyr/mgmt/mcumgr/grp/os_mgmt/os_mgmt_callbacks.h>
#include <zephyr/settings/settings.h>

#include "app.h"

LOG_MODULE_REGISTER(smp_hooks, LOG_LEVEL_INF);

#define VAL_MAX 128

static const char *const writable[] = {
	"host", "port", "user", "prefix", "discovery", "lpr", "min_amp", "fw_url", "ntp", "tz",
};

/* NULL when `key` (without "app/") may take `val`, else why not. */
static const char *check(const char *key, const char *val)
{
	bool ok = false;

	for (size_t i = 0; !ok && i < ARRAY_SIZE(writable); i++) {
		ok = !strcmp(key, writable[i]);
	}
	if (!ok) {
		return "not writable over SMP";
	}
	if (!strcmp(key, "lpr") && (atol(val) < 1 || atol(val) > 10000000)) {
		return "not 1-10000000 µL";
	}
	if (!strcmp(key, "min_amp") && (atol(val) < 0 || atol(val) > MIN_AMP_MAX)) {
		return "not 0-20000";
	}
	if (!strcmp(key, "tz") && !clock_tz_valid(val)) {
		return "not a POSIX TZ string";
	}
	return NULL;
}

static enum mgmt_cb_return access_cb(uint32_t event, enum mgmt_cb_return prev_status,
				     int32_t *rc, uint16_t *group, bool *abort_more, void *data,
				     size_t data_size)
{
	const struct settings_mgmt_access *a = data;
	char val[VAL_MAX + 1];
	const char *why = "only writes";

	if (a->access == SETTINGS_ACCESS_WRITE && a->name && !strncmp(a->name, "app/", 4)) {
		size_t len = *a->val_length;

		why = "value too long";
		if (len <= VAL_MAX) {
			memcpy(val, a->val, len);
			val[len] = '\0';
			why = check(a->name + 4, val);
		}
		/* Stored like `settings write string`: the characters, no NUL. */
		if (!why && settings_save_one(a->name, val, len)) {
			why = "storing failed";
		}
		if (!why) {
			LOG_INF("%s set over SMP; applies after a restart", a->name);
			return MGMT_CB_OK;
		}
	} else if (a->access == SETTINGS_ACCESS_WRITE) {
		why = "not writable over SMP";
	}
	LOG_WRN("SMP settings refused (%s): %s", a->name ? a->name : "-", why);
	*rc = MGMT_ERR_EACCESSDENIED;
	return MGMT_CB_ERROR_RC;
}

static enum mgmt_cb_return reset_cb(uint32_t event, enum mgmt_cb_return prev_status,
				    int32_t *rc, uint16_t *group, bool *abort_more, void *data,
				    size_t data_size)
{
	LOG_WRN("restart: requested over SMP");
	mqtt_ha_going_down(); /* MCUmgr resets 250 ms later */
	log_panic(); /* flush the log before that */
	return MGMT_CB_OK;
}

static struct mgmt_callback settings_hook = {
	.callback = access_cb,
	.event_id = MGMT_EVT_OP_SETTINGS_MGMT_ACCESS,
};
static struct mgmt_callback reset_hook = {
	.callback = reset_cb,
	.event_id = MGMT_EVT_OP_OS_MGMT_RESET,
};

static int smp_hooks_init(void)
{
	mgmt_callback_register(&settings_hook);
	mgmt_callback_register(&reset_hook);
	return 0;
}

SYS_INIT(smp_hooks_init, APPLICATION, 99);
