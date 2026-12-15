/* SPDX-License-Identifier: Apache-2.0 */
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <zephyr/app_version.h>

#include "app.h"

LOG_MODULE_REGISTER(app, LOG_LEVEL_INF);

int main(void)
{
	app_config_init();
	LOG_INF("zephyr-water-meter %s, device %s", APP_VERSION_STRING, app_device_id());

	settings_subsys_init();
	settings_load();

	diag_init();
	health_init();

	meter_init();
	clock_init();
	button_init();
	wifi_start();
	web_start();
	mqtt_ha_start();
	return 0;
}
