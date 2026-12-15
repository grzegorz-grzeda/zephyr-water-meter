/* SPDX-License-Identifier: Apache-2.0 */
/*
 * The water meter: a QMC5883L magnetometer on I2C0 next to the meter's
 * coupling magnet, read at 200 Hz on its DRDY pin by a thread of its own.
 * counter.c turns the samples into Revolutions; each adds app/lpr (µL per
 * Revolution) to the meter reading.
 *
 * The reading lives in settings (state/total, µL) and is written once a minute
 * while it changes and before a planned restart: a power cut loses at most the
 * last minute of counting (no battery, by design).
 *
 * Flow is the volume of the last 10 s. Home Assistant gets the meter every
 * 10 s while water runs, once when it stops, and every minute otherwise.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <zephyr/shell/shell.h>
#include <zephyr/task_wdt/task_wdt.h>

#include "app.h"
#include "counter.h"
#include "fixed.h"

LOG_MODULE_REGISTER(meter, LOG_LEVEL_INF);

#define QMC_ADDR      0x0d
#define QMC_DATA      0x00 /* X, Y, Z little-endian, then status */
#define QMC_STATUS_DRDY BIT(0)
#define QMC_STATUS_DOR  BIT(2) /* a sample was skipped (read too late) */
#define QMC_CTRL1     0x09
#define QMC_CTRL2     0x0a
#define QMC_SETRESET  0x0b
#define QMC_CHIP_ID   0x0d
/* OSR 512, range 2 G (12000 counts/G), 200 Hz, continuous */
#define QMC_MODE      0x0d

#define FLOW_WINDOW   10   /* s */
#define IDLE_PUBLISH  60   /* s */
#define SAVE_EVERY    60   /* s */
#define WDT_MS        2000
#define RETRY_S       10

static const struct device *const i2c = DEVICE_DT_GET(DT_NODELABEL(i2c0));
static const struct gpio_dt_spec drdy = GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), drdy_gpios);
static struct gpio_callback drdy_cb;
static K_SEM_DEFINE(drdy_sem, 0, 1);

static struct k_spinlock lock;
static struct counter ctr;
static uint64_t total_ul;      /* the meter reading */
static uint64_t saved_ul;      /* what state/total holds */
static bool have_saved;
static uint32_t cal_revs;
static bool cal_on;
static atomic_t present;
static int16_t last_xyz[3];
static uint32_t samples, skipped, errors;
static uint32_t rate; /* samples in the last second */

/* Revolutions per second over the flow window, newest at [head]. */
static uint32_t win[FLOW_WINDOW];
static int head;
static uint32_t revs_prev;
static uint32_t samples_prev;
static int idle_s, save_s;
static bool was_flowing;

/* ---- stored reading: state/total ---- */

static int state_set(const char *key, size_t len, settings_read_cb read_cb, void *cb_arg)
{
	if (!strcmp(key, "total") && len == sizeof(saved_ul)) {
		uint64_t v;

		if (read_cb(cb_arg, &v, sizeof(v)) != sizeof(v)) {
			return -EIO;
		}
		k_spinlock_key_t k = k_spin_lock(&lock);

		total_ul = saved_ul = v;
		have_saved = true;
		k_spin_unlock(&lock, k);
		return 0;
	}
	return -ENOENT;
}

SETTINGS_STATIC_HANDLER_DEFINE(state, "state", NULL, state_set, NULL, NULL);

uint64_t meter_total_ul(void)
{
	k_spinlock_key_t k = k_spin_lock(&lock);
	uint64_t v = total_ul;

	k_spin_unlock(&lock, k);
	return v;
}

void meter_save_now(void)
{
	uint64_t v = meter_total_ul();

	if (have_saved && v == saved_ul) {
		return;
	}
	if (settings_save_one("state/total", &v, sizeof(v)) == 0) {
		saved_ul = v;
		have_saved = true;
	} else {
		LOG_ERR("saving the reading failed");
	}
}

int meter_set_total(uint64_t ul)
{
	k_spinlock_key_t k = k_spin_lock(&lock);

	total_ul = ul;
	k_spin_unlock(&lock, k);
	meter_save_now();
	mqtt_ha_meter_changed();
	return 0;
}

int meter_set_lpr(uint32_t ul)
{
	char v[24];

	if (ul == 0 || ul > 10 * UL_PER_L) {
		return -EINVAL;
	}
	app_cfg.lpr_ul = ul;
	snprintf(v, sizeof(v), "%u", ul);
	mqtt_ha_settings_changed();
	return app_config_save("lpr", v);
}

int meter_set_min_amp(uint16_t n)
{
	char v[8];

	if (n > MIN_AMP_MAX) {
		return -EINVAL;
	}
	app_cfg.min_amp = n;
	snprintf(v, sizeof(v), "%u", n);
	mqtt_ha_settings_changed();
	return app_config_save("min_amp", v);
}

bool meter_present(void)
{
	return atomic_get(&present);
}

static uint32_t flow_revs(void)
{
	uint32_t n = 0;

	for (int i = 0; i < FLOW_WINDOW; i++) {
		n += win[i];
	}
	return n;
}

int meter_json(char *buf, size_t size)
{
	char tot[32], flow[16];
	k_spinlock_key_t k = k_spin_lock(&lock);
	uint64_t t = total_ul;
	uint32_t revs = ctr.revs;
	int32_t amp = counter_amplitude(&ctr, ctr.axis);
	char axis = "xyz"[ctr.axis];
	k_spin_unlock(&lock, k);
	uint32_t fr = flow_revs();
	uint32_t ml = meter_flow_ml_min(fr, app_cfg.lpr_ul, FLOW_WINDOW * 1000);

	meter_format_m3(tot, sizeof(tot), t);
	fixed_format(flow, sizeof(flow), ml / 10, 2);
	return snprintf(buf, size,
			"{\"total\":%s,\"flow\":%s,\"flowing\":%s,\"revs\":%u,\"amp\":%d,"
			"\"axis\":\"%c\",\"sensor\":%s,\"rate\":%u,\"skipped\":%u}",
			tot, flow, fr ? "true" : "false", revs, amp, axis,
			meter_present() ? "true" : "false", rate, skipped);
}

int meter_settings_json(char *buf, size_t size)
{
	char lpr[24];

	meter_format_lpr(lpr, sizeof(lpr), app_cfg.lpr_ul);
	return snprintf(buf, size, "{\"lpr\":%s,\"min_amp\":%u}", lpr, app_cfg.min_amp);
}

/* ---- once a second: flow window, publishing, saving ---- */

static void tick_handler(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(tick_work, tick_handler);

static void tick_handler(struct k_work *work)
{
	k_work_reschedule(&tick_work, K_SECONDS(1));

	k_spinlock_key_t k = k_spin_lock(&lock);
	uint32_t revs = ctr.revs;
	uint32_t s = samples;
	k_spin_unlock(&lock, k);

	head = (head + 1) % FLOW_WINDOW;
	win[head] = revs - revs_prev;
	revs_prev = revs;
	rate = s - samples_prev;
	samples_prev = s;

	bool flowing = flow_revs() > 0;

	if (flowing && head == 0) {
		mqtt_ha_meter_changed(); /* every 10 s while water runs */
		idle_s = 0;
	} else if (!flowing && was_flowing) {
		mqtt_ha_meter_changed(); /* flow back to 0 */
		idle_s = 0;
	} else if (++idle_s >= IDLE_PUBLISH) {
		mqtt_ha_meter_changed();
		idle_s = 0;
	}
	was_flowing = flowing;
	if (++save_s >= SAVE_EVERY) {
		save_s = 0;
		meter_save_now(); /* no write when nothing changed */
	}
}

/* ---- the sensor ---- */

static int qmc_write(uint8_t reg, uint8_t val)
{
	return i2c_reg_write_byte(i2c, QMC_ADDR, reg, val);
}

static int qmc_init(void)
{
	uint8_t id;
	int rc = i2c_reg_read_byte(i2c, QMC_ADDR, QMC_CHIP_ID, &id);

	if (rc) {
		return rc;
	}
	if (id != 0xff) {
		LOG_WRN("chip ID 0x%02x at 0x%02x, not a QMC5883L", id, QMC_ADDR);
		return -ENODEV;
	}
	rc = qmc_write(QMC_CTRL2, 0x80); /* soft reset */
	k_msleep(10);
	rc = rc ?: qmc_write(QMC_SETRESET, 0x01);
	rc = rc ?: qmc_write(QMC_CTRL2, 0x00); /* DRDY pin on, no pointer roll-over */
	rc = rc ?: qmc_write(QMC_CTRL1, QMC_MODE);
	return rc;
}

static void drdy_isr(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
	k_sem_give(&drdy_sem);
}

static void sample(const uint8_t raw[7])
{
	int16_t xyz[3] = {
		(int16_t)(raw[0] | raw[1] << 8),
		(int16_t)(raw[2] | raw[3] << 8),
		(int16_t)(raw[4] | raw[5] << 8),
	};
	k_spinlock_key_t k = k_spin_lock(&lock);

	samples++;
	if (raw[6] & QMC_STATUS_DOR) {
		skipped++;
	}
	memcpy(last_xyz, xyz, sizeof(xyz));
	if (counter_feed(&ctr, xyz, app_cfg.min_amp)) {
		total_ul += app_cfg.lpr_ul;
		cal_revs += cal_on;
	}
	k_spin_unlock(&lock, k);
}

static void meter_thread(void)
{
	int ch = health_wdt_add(WDT_MS, "meter");
	uint8_t raw[7];

	for (;;) {
		task_wdt_feed(ch);
		if (!meter_present()) {
			if (device_is_ready(i2c) && qmc_init() == 0) {
				LOG_INF("QMC5883L found, sampling at 200 Hz");
				atomic_set(&present, 1);
				errors = 0;
				mqtt_ha_meter_changed();
				continue;
			}
			for (int i = 0; i < RETRY_S; i++) {
				task_wdt_feed(ch);
				k_sleep(K_SECONDS(1));
			}
			continue;
		}
		/* DRDY wakes us; the timeout covers a missed edge. */
		k_sem_take(&drdy_sem, K_MSEC(10));
		if (i2c_burst_read(i2c, QMC_ADDR, QMC_DATA, raw, sizeof(raw))) {
			if (++errors >= 50) {
				LOG_ERR("QMC5883L lost; looking for it again");
				atomic_set(&present, 0);
				mqtt_ha_meter_changed();
			}
			k_msleep(5);
			continue;
		}
		errors = 0;
		if (raw[6] & QMC_STATUS_DRDY) {
			sample(raw);
		}
	}
}

K_THREAD_DEFINE(meter_tid, 1536, meter_thread, NULL, NULL, NULL, 5, 0, SYS_FOREVER_MS);

int meter_init(void)
{
	counter_init(&ctr);
	if (gpio_is_ready_dt(&drdy) && gpio_pin_configure_dt(&drdy, GPIO_INPUT) == 0 &&
	    gpio_pin_interrupt_configure_dt(&drdy, GPIO_INT_EDGE_TO_ACTIVE) == 0) {
		gpio_init_callback(&drdy_cb, drdy_isr, BIT(drdy.pin));
		gpio_add_callback_dt(&drdy, &drdy_cb);
	} else {
		LOG_WRN("DRDY pin not set up: polling the sensor");
	}
	char tot[32];

	meter_format_m3(tot, sizeof(tot), meter_total_ul());
	LOG_INF("reading %s m³", tot);
	k_thread_start(meter_tid);
	k_work_reschedule(&tick_work, K_SECONDS(1));
	return 0;
}

/* ---- shell ---- */

static int cmd_meter(const struct shell *sh, size_t argc, char **argv)
{
	char buf[256];

	meter_json(buf, sizeof(buf));
	shell_print(sh, "%s", buf);
	meter_settings_json(buf, sizeof(buf));
	shell_print(sh, "%s", buf);
	return 0;
}

static int cmd_set(const struct shell *sh, size_t argc, char **argv)
{
	uint64_t ul;

	if (meter_parse_m3(argv[1], &ul)) {
		shell_error(sh, "m³ with at most 6 decimals, e.g. 305.6952");
		return -EINVAL;
	}
	meter_set_total(ul);
	shell_print(sh, "reading set to %s m³", argv[1]);
	return 0;
}

static int cmd_lpr(const struct shell *sh, size_t argc, char **argv)
{
	uint32_t ul;

	if (meter_parse_lpr(argv[1], &ul)) {
		shell_error(sh, "litres per Revolution, 0.000001 to 10");
		return -EINVAL;
	}
	return meter_set_lpr(ul);
}

static int cmd_minamp(const struct shell *sh, size_t argc, char **argv)
{
	char *end;
	unsigned long n = strtoul(argv[1], &end, 10);

	if (*end || end == argv[1] || n > MIN_AMP_MAX) {
		shell_error(sh, "0-%u counts", MIN_AMP_MAX);
		return -EINVAL;
	}
	return meter_set_min_amp((uint16_t)n);
}

static int cmd_cal(const struct shell *sh, size_t argc, char **argv)
{
	if (!strcmp(argv[1], "start") && argc == 2) {
		k_spinlock_key_t k = k_spin_lock(&lock);

		cal_revs = 0;
		cal_on = true;
		k_spin_unlock(&lock, k);
		shell_print(sh, "calibration on: draw a known volume, then `meter cal end <litres>`");
		return 0;
	}
	if (!strcmp(argv[1], "end") && argc == 3) {
		uint64_t l;

		if (fixed_parse(argv[2], 6, 1000 * UL_PER_L, &l)) {
			shell_error(sh, "litres drawn, e.g. 10 or 9.85");
			return -EINVAL;
		}
		k_spinlock_key_t k = k_spin_lock(&lock);
		uint32_t revs = cal_revs;

		cal_on = false;
		k_spin_unlock(&lock, k);
		uint32_t lpr = meter_calibrate(l, revs);

		if (!lpr) {
			shell_error(sh, "%u Revolutions: no usable result", revs);
			return -EINVAL;
		}
		char v[24];

		meter_format_lpr(v, sizeof(v), lpr);
		shell_print(sh, "%u Revolutions: %s L per Revolution, stored", revs, v);
		return meter_set_lpr(lpr);
	}
	shell_error(sh, "meter cal start | meter cal end <litres>");
	return -EINVAL;
}

/* Raw samples for placing the sensor: 10 lines a second for `s` seconds. */
static int cmd_raw(const struct shell *sh, size_t argc, char **argv)
{
	int s = argc > 1 ? atoi(argv[1]) : 5;

	for (int i = 0; i < CLAMP(s, 1, 60) * 10; i++) {
		k_spinlock_key_t k = k_spin_lock(&lock);
		int16_t x = last_xyz[0], y = last_xyz[1], z = last_xyz[2];
		int32_t ax = counter_amplitude(&ctr, 0), ay = counter_amplitude(&ctr, 1),
			az = counter_amplitude(&ctr, 2);
		uint32_t revs = ctr.revs;
		k_spin_unlock(&lock, k);

		shell_print(sh, "x %6d y %6d z %6d | swing %5d %5d %5d | revs %u", x, y, z, ax,
			    ay, az, revs);
		k_msleep(100);
	}
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(meter_cmds,
	SHELL_CMD_ARG(set, NULL, "Set the meter reading: set <m³>", cmd_set, 2, 0),
	SHELL_CMD_ARG(lpr, NULL, "Litres per Revolution: lpr <litres>", cmd_lpr, 2, 0),
	SHELL_CMD_ARG(minamp, NULL, "Minimum swing that counts: minamp <counts>", cmd_minamp,
		      2, 0),
	SHELL_CMD_ARG(cal, NULL, "Calibrate: cal start, then cal end <litres>", cmd_cal, 2, 1),
	SHELL_CMD_ARG(raw, NULL, "Raw samples and swing: raw [seconds]", cmd_raw, 1, 1),
	SHELL_SUBCMD_SET_END);
SHELL_CMD_REGISTER(meter, &meter_cmds, "Water meter: reading, flow, sensor", cmd_meter);
