/* SPDX-License-Identifier: Apache-2.0 */
/*
 * BOOT button (alias sw0, GPIO9): a short press publishes the meter now;
 * holding it for FACTORY_HOLD erases the settings partition (Wi-Fi, MQTT,
 * settings and the stored reading) and reboots.
 */
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/reboot.h>

#include "app.h"

LOG_MODULE_REGISTER(button, LOG_LEVEL_INF);

#define DEBOUNCE_MS   40
#define SHORT_MAX_MS  1000
#define FACTORY_HOLD  K_SECONDS(10)

static const struct gpio_dt_spec btn = GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios);
static struct gpio_callback btn_cb;
static int64_t pressed_at;

static void press_handler(struct k_work *work)
{
	mqtt_ha_meter_changed();
}
static K_WORK_DEFINE(press_work, press_handler);

static void factory_handler(struct k_work *work)
{
	const struct flash_area *fa;

	LOG_WRN("factory reset: erasing settings");
	if (flash_area_open(PARTITION_ID(storage_partition), &fa) == 0) {
		flash_area_erase(fa, 0, fa->fa_size);
		flash_area_close(fa);
	}
	k_sleep(K_MSEC(500));
	app_reboot("factory reset");
}
static K_WORK_DELAYABLE_DEFINE(factory_work, factory_handler);

static void btn_isr(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
	int64_t now = k_uptime_get();

	if (gpio_pin_get_dt(&btn)) {
		pressed_at = now;
		k_work_reschedule(&factory_work, FACTORY_HOLD);
		return;
	}
	k_work_cancel_delayable(&factory_work);
	if (pressed_at && now - pressed_at >= DEBOUNCE_MS && now - pressed_at <= SHORT_MAX_MS) {
		k_work_submit(&press_work);
	}
	pressed_at = 0;
}

int button_init(void)
{
	int rc = gpio_pin_configure_dt(&btn, GPIO_INPUT);

	rc = rc ?: gpio_pin_interrupt_configure_dt(&btn, GPIO_INT_EDGE_BOTH);
	if (rc) {
		LOG_ERR("button: %d", rc);
		return rc;
	}
	gpio_init_callback(&btn_cb, btn_isr, BIT(btn.pin));
	return gpio_add_callback_dt(&btn, &btn_cb);
}
