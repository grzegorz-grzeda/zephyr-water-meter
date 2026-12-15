/* SPDX-License-Identifier: Apache-2.0 */
#ifndef APP_H_
#define APP_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <zephyr/toolchain.h>

/* Minimum swing that counts, raw magnetometer counts (2 G range: 120 per µT). */
#define MIN_AMP_MAX 20000

/* Runtime configuration, from settings ("app/..."), defaults from Kconfig. */
struct app_config {
	char mqtt_host[64];
	uint16_t mqtt_port;
	char mqtt_user[32];
	char mqtt_pass[64];
	char topic_prefix[32];
	char discovery_prefix[32];
	uint32_t lpr_ul;           /* volume per Revolution, µL */
	uint16_t min_amp;          /* minimum swing that counts, raw counts */
	char fw_url[128];          /* HTTP FOTA image, e.g. served by HA's /local/ */
	char ntp_server[64];       /* asked after the DHCP-offered one; "" = none */
	char tz[48];               /* POSIX TZ string */
};

extern struct app_config app_cfg;

/* Lowercase hex hardware ID, stable per chip. */
const char *app_device_id(void);
int app_config_init(void);
/* Store a short value as a string: app/<key> = <val>. */
int app_config_save(const char *key, const char *val);

/* Diagnostics (diag.c). */
void diag_init(void);
const char *diag_reset_cause(void);
int diag_json(char *buf, size_t size);

/* The water meter (meter.c): QMC5883L sampling, Revolutions, the reading. */
int meter_init(void);
bool meter_present(void);
uint64_t meter_total_ul(void);
/* Set the reading (µL), stored at once. */
int meter_set_total(uint64_t ul);
/* Set and store litres per Revolution (µL, 1 .. 10 L). */
int meter_set_lpr(uint32_t ul);
/* Set and store the minimum swing that counts (0 .. MIN_AMP_MAX). */
int meter_set_min_amp(uint16_t n);
/* {"total":305.695200,"flow":6.20,"flowing":true,"revs":..,"amp":..,"axis":"x",
 *  "sensor":true,"rate":200,"skipped":0}: total m³, flow L/min (last 10 s). */
int meter_json(char *buf, size_t size);
/* {"lpr":0.100000,"min_amp":300} */
int meter_settings_json(char *buf, size_t size);
/* Store the reading now if it changed (before a planned restart). */
void meter_save_now(void);

/* Wall clock (clock.c): SNTP into the realtime clock, local time from app/tz. */
struct clock_local {
	int year, month, day, hour, min, sec;
	int wday;       /* 0 = Sunday */
	int32_t offset; /* seconds east of UTC, daylight saving included */
	char zone[8];   /* "CET", "CEST" */
};
int clock_init(void);
int clock_now(int64_t *t);       /* Unix time; -EAGAIN until the first sync */
int clock_synced_at(int64_t *t); /* when the last sync was; -EAGAIN before */
int clock_local(int64_t t, struct clock_local *out);
int clock_format(char *buf, size_t size, int64_t t); /* "2026-12-08 14:03:05 CET" */
int clock_iso(char *buf, size_t size, int64_t t);    /* "2026-12-08T14:03:05+01:00" */
bool clock_tz_valid(const char *s);
void clock_sync_now(void);
int clock_set_server(const char *host); /* "" = DHCP's only; stored */
int clock_set_tz(const char *tz);       /* -EINVAL unless a POSIX TZ string; stored */

/* BOOT button: 10 s hold = factory reset. */
int button_init(void);

/* Health (health.c): task watchdog and image confirmation. */
int health_init(void);
int health_wdt_add(uint32_t timeout_ms, const char *name); /* channel or < 0 */
const char *health_wdt_task(void); /* task that starved before this boot, or NULL */
void health_image_ok(void); /* confirm a new image: it reached the broker */
/* Planned restart: the reading is stored, Home Assistant is told (MQTT
 * "offline"), then reboot. */
FUNC_NORETURN void app_reboot(const char *why);

void wifi_start(void);

/* Setup mode (provision.c): open AP + captive portal when no Wi-Fi is stored. */
int provision_start(void);
bool provision_active(void);

/* Configuration page (web.c). */
int web_start(void);
void web_set_admin(const char *pass); /* from settings app/admin */
void web_set_token(const char *token); /* from settings app/api_token */

void mqtt_ha_start(void);
void mqtt_ha_meter_changed(void);    /* publish the meter (reading, flow) */
void mqtt_ha_settings_changed(void); /* litres per Revolution, minimum swing */
void mqtt_ha_clock_changed(void);    /* first sync or new zone: republish diag */
/* Publish "offline" (retained) and disconnect cleanly, at most 3 s; no reconnect after. */
void mqtt_ha_going_down(void);
/* FOTA progress for HA's update entity: 0-100 %, -1 = done or failed. */
void mqtt_ha_fota_progress(int pct);

/* HTTP FOTA (fota.c): download `url` (NULL = app/fw_url) to slot 1, test-boot it. */
int fota_start(const char *url);

#endif
