/* SPDX-License-Identifier: Apache-2.0 */
/* Diagnostics for Home Assistant: Wi-Fi link, address, uptime, reset cause, clock. */
#include <stdio.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_ip.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/wifi_mgmt.h>
#include <zephyr/shell/shell.h>

#include "app.h"

static const char *reset_cause = "unknown";

static const char *cause_name(uint32_t c)
{
	static const struct {
		uint32_t bit;
		const char *name;
	} names[] = {
		{RESET_WATCHDOG, "watchdog"}, {RESET_BROWNOUT, "brownout"},
		{RESET_CPU_LOCKUP, "lockup"}, {RESET_SOFTWARE, "software"},
		{RESET_POR, "power-on"},      {RESET_PIN, "pin"},
		{RESET_DEBUG, "debug"},       {RESET_LOW_POWER_WAKE, "wake"},
	};

	for (size_t i = 0; i < ARRAY_SIZE(names); i++) {
		if (c & names[i].bit) {
			return names[i].name;
		}
	}
	return "unknown";
}

void diag_init(void)
{
	uint32_t cause;

	static char wdt[32];
	const char *task = health_wdt_task();

	if (hwinfo_get_reset_cause(&cause) == 0) {
		reset_cause = cause_name(cause);
		hwinfo_clear_reset_cause();
	}
	if (task) {
		/* Our task watchdog reboots in software; name the starving task. */
		snprintf(wdt, sizeof(wdt), "watchdog: %s", task);
		reset_cause = wdt;
	}
}

const char *diag_reset_cause(void)
{
	return reset_cause;
}

int diag_json(char *buf, size_t size)
{
	struct net_if *iface = net_if_get_wifi_sta();
	struct wifi_iface_status st = {0};
	char ip[NET_IPV4_ADDR_LEN] = "";
	struct net_in_addr *addr = iface ? net_if_ipv4_get_global_addr(iface, NET_ADDR_PREFERRED)
					 : NULL;

	if (iface) {
		net_mgmt(NET_REQUEST_WIFI_IFACE_STATUS, iface, &st, sizeof(st));
	}
	if (addr) {
		net_addr_ntop(NET_AF_INET, addr, ip, sizeof(ip));
	}
	/* "time": local, for people; "synced": ISO 8601 for HA's timestamp sensor */
	char clk[96] = ",\"time\":null,\"synced\":null";
	int64_t now, at;

	if (clock_now(&now) == 0 && clock_synced_at(&at) == 0) {
		char t[40], s[32];

		clock_format(t, sizeof(t), now);
		clock_iso(s, sizeof(s), at);
		snprintf(clk, sizeof(clk), ",\"time\":\"%s\",\"synced\":\"%s\"", t, s);
	}
	return snprintf(buf, size,
			"{\"rssi\":%d,\"ssid\":\"%s\",\"channel\":%u,\"ip\":\"%s\","
			"\"uptime\":%u,\"reset\":\"%s\"%s}",
			st.rssi, st.ssid, st.channel, ip, (uint32_t)(k_uptime_get() / 1000),
			reset_cause, clk);
}

static void hang_handler(struct k_work *work)
{
	for (;;) {
		k_busy_wait(USEC_PER_SEC);
	}
}
static K_WORK_DEFINE(hang_work, hang_handler);

static int cmd_diag(const struct shell *sh, size_t argc, char **argv)
{
	char buf[384];

	if (argc == 2 && !strcmp(argv[1], "hang")) {
		shell_warn(sh, "blocking the system work queue; the watchdog reboots in ~10 s");
		k_work_submit(&hang_work);
		return 0;
	}
	diag_json(buf, sizeof(buf));
	shell_print(sh, "%s", buf);
	return 0;
}

SHELL_CMD_ARG_REGISTER(diag, NULL,
		       "Diagnostics as published to HA; `diag hang` tests the watchdog",
		       cmd_diag, 1, 1);
