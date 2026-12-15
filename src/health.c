/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Health: task watchdog and image confirmation.
 *
 * Watchdog channels: the system work queue (meter tick, Wi-Fi, saves, button) is fed
 * by a work item every second; the MQTT thread feeds its own channel. A
 * channel that starves reboots the chip; the hardware watchdog backs up the
 * task watchdog itself. The reason survives the reboot in no-init RAM and
 * shows up as the "Last reset" diagnostic.
 *
 * A new image (after FOTA) is confirmed only once it has reached the MQTT
 * broker. If it doesn't within CONFIRM_TIMEOUT it reboots, and MCUboot goes
 * back to the previous image.
 */
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/dfu/mcuboot.h>
#include <zephyr/logging/log.h>
#include <zephyr/logging/log_ctrl.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/task_wdt/task_wdt.h>

#include "app.h"

LOG_MODULE_REGISTER(health, LOG_LEVEL_INF);

#define WORKQ_PERIOD    K_SECONDS(1)
#define WORKQ_TIMEOUT   10000
#define CONFIRM_TIMEOUT K_MINUTES(5)
#define WDT_MAGIC       0x77647421U

static __noinit uint32_t wdt_magic;
static __noinit char wdt_task[16];
static int workq_ch = -1;

static void wdt_expired(int channel, void *name)
{
	wdt_magic = WDT_MAGIC;
	strncpy(wdt_task, name, sizeof(wdt_task) - 1);
	wdt_task[sizeof(wdt_task) - 1] = '\0';
	sys_reboot(SYS_REBOOT_COLD);
}

const char *health_wdt_task(void)
{
	static char task[16];

	if (wdt_magic != WDT_MAGIC) {
		return NULL;
	}
	wdt_magic = 0;
	memcpy(task, wdt_task, sizeof(task));
	task[sizeof(task) - 1] = '\0';
	return task;
}

static void workq_feed(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(workq_work, workq_feed);

static void workq_feed(struct k_work *work)
{
	task_wdt_feed(workq_ch);
	k_work_reschedule(&workq_work, WORKQ_PERIOD);
}

int health_wdt_add(uint32_t timeout_ms, const char *name)
{
	return task_wdt_add(timeout_ms, wdt_expired, (void *)name);
}

FUNC_NORETURN void app_reboot(const char *why)
{
	LOG_WRN("restart: %s", why);
	meter_save_now();
	mqtt_ha_going_down();
	k_sleep(K_MSEC(200)); /* let TCP send it */
	log_panic(); /* flush the log: deferred lines would be lost */
	sys_reboot(SYS_REBOOT_COLD);
}

static void confirm_timeout(struct k_work *work)
{
	LOG_ERR("new image never reached the broker; rebooting to the previous one");
	k_sleep(K_SECONDS(1));
	sys_reboot(SYS_REBOOT_COLD);
}
static K_WORK_DELAYABLE_DEFINE(confirm_work, confirm_timeout);

void health_image_ok(void)
{
	if (!boot_is_img_confirmed()) {
		k_work_cancel_delayable(&confirm_work);
		boot_write_img_confirmed();
		LOG_INF("image confirmed");
	}
}

int health_init(void)
{
	const struct device *hw = DEVICE_DT_GET_OR_NULL(DT_ALIAS(watchdog0));
	int rc = task_wdt_init(hw && device_is_ready(hw) ? hw : NULL);

	if (rc) {
		LOG_ERR("task wdt: %d", rc);
		return rc;
	}
	workq_ch = health_wdt_add(WORKQ_TIMEOUT, "sysworkq");
	k_work_reschedule(&workq_work, K_NO_WAIT);

	if (!boot_is_img_confirmed()) {
		LOG_INF("new image: confirming after the first MQTT connection");
		k_work_reschedule(&confirm_work, CONFIRM_TIMEOUT);
	}
	return workq_ch < 0 ? workq_ch : 0;
}
