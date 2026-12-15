/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Wall clock: SNTP sets Zephyr's realtime clock (UTC), and app/tz, a POSIX
 * TZ string, turns it into local time with daylight saving.
 *
 * A thread syncs once the Wi-Fi station has an address, then every hour;
 * failures retry after 30 s, doubling up to 15 min. It asks the NTP server
 * the router hands out by DHCP (option 42) first, then app/ntp. The chip has
 * no battery-backed clock: after every boot the time is unknown until the
 * first sync, and clock_now() says so.
 */
#include <stdio.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_ip.h>
#include <zephyr/net/sntp.h>
#include <zephyr/net/socket.h>
#include <zephyr/shell/shell.h>
#include <zephyr/sys/clock.h>

#include "app.h"
#include "tz.h"

LOG_MODULE_REGISTER(clock, LOG_LEVEL_INF);

#define RESYNC_S      3600
#define RETRY_MIN_S   30
#define RETRY_MAX_S   900
#define QUERY_MS      2000 /* per address */

static K_MUTEX_DEFINE(lock);
static K_SEM_DEFINE(kick, 0, 1);
static struct tz zone;
static bool synced;
static int64_t synced_at;     /* Unix time of the last sync */
static char synced_from[64];  /* server it came from */
static int last_err;

int clock_now(int64_t *t)
{
	struct timespec ts;

	if (!synced || sys_clock_gettime(SYS_CLOCK_REALTIME, &ts)) {
		return -EAGAIN;
	}
	*t = ts.tv_sec;
	return 0;
}

int clock_local(int64_t t, struct clock_local *out)
{
	struct tz_tm tm;
	bool dst;

	k_mutex_lock(&lock, K_FOREVER);
	out->offset = tz_offset(&zone, t, &dst);
	strcpy(out->zone, dst ? zone.dst_name : zone.std_name);
	k_mutex_unlock(&lock);
	tz_civil(t + out->offset, &tm);
	out->year = (int)tm.year;
	out->month = tm.month;
	out->day = tm.day;
	out->hour = tm.hour;
	out->min = tm.min;
	out->sec = tm.sec;
	out->wday = tm.wday;
	return 0;
}

int clock_format(char *buf, size_t size, int64_t t)
{
	struct clock_local l;

	clock_local(t, &l);
	return snprintf(buf, size, "%04d-%02d-%02d %02d:%02d:%02d %s", l.year, l.month, l.day,
			l.hour, l.min, l.sec, l.zone);
}

int clock_iso(char *buf, size_t size, int64_t t)
{
	struct clock_local l;
	int32_t off;

	clock_local(t, &l);
	off = l.offset < 0 ? -l.offset : l.offset;
	return snprintf(buf, size, "%04d-%02d-%02dT%02d:%02d:%02d%c%02d:%02d", l.year, l.month,
			l.day, l.hour, l.min, l.sec, l.offset < 0 ? '-' : '+', off / 3600,
			off / 60 % 60);
}

int clock_synced_at(int64_t *t)
{
	if (!synced) {
		return -EAGAIN;
	}
	*t = synced_at;
	return 0;
}

bool clock_tz_valid(const char *s)
{
	struct tz z;

	return tz_parse(s, &z) == 0;
}

static bool has_address(void)
{
	struct net_if *iface = net_if_get_wifi_sta();

	return iface && net_if_ipv4_get_global_addr(iface, NET_ADDR_PREFERRED);
}

/* One server, the address in `sa`; 0 on an answer. */
static int ask(struct net_sockaddr_in *sa, struct sntp_time *ts)
{
	return sntp_simple_addr((struct net_sockaddr *)sa, sizeof(*sa), QUERY_MS, ts);
}

/*
 * `name` = NULL: the router's server, from DHCP. Otherwise every IPv4 address
 * of `name` in turn (pool.ntp.org hands out several and some do not answer);
 * sntp_simple() would ask for any family and stop at the first address.
 */
static int query(const char *name, struct sntp_time *ts)
{
	struct net_if *iface = net_if_get_wifi_sta();
	struct net_sockaddr_in sa = {.sin_family = NET_AF_INET, .sin_port = net_htons(123)};
	struct zsock_addrinfo hints = {.ai_family = NET_AF_INET, .ai_socktype = NET_SOCK_DGRAM};
	struct zsock_addrinfo *res;
	int rc = -ETIMEDOUT;

	if (!name) {
		if (!iface || net_ipv4_is_addr_unspecified(&iface->config.dhcpv4.ntp_addr)) {
			return -ENOENT;
		}
		sa.sin_addr = iface->config.dhcpv4.ntp_addr;
		return ask(&sa, ts);
	}
	if (zsock_getaddrinfo(name, "123", &hints, &res)) {
		return -EHOSTUNREACH;
	}
	for (struct zsock_addrinfo *ai = res; ai && rc; ai = ai->ai_next) {
		memcpy(&sa, ai->ai_addr, MIN(ai->ai_addrlen, sizeof(sa)));
		rc = ask(&sa, ts);
	}
	zsock_freeaddrinfo(res);
	return rc;
}

static int sync_once(void)
{
	struct net_if *iface = net_if_get_wifi_sta();
	struct sntp_time ts;
	char from[64] = "";
	int rc = query(NULL, &ts);

	if (rc == 0) {
		net_addr_ntop(NET_AF_INET, &iface->config.dhcpv4.ntp_addr, from, sizeof(from));
	} else if (app_cfg.ntp_server[0]) {
		rc = query(app_cfg.ntp_server, &ts);
		strncpy(from, app_cfg.ntp_server, sizeof(from) - 1);
	} else if (rc == -ENOENT) {
		rc = -EDESTADDRREQ; /* no server at all */
	}
	if (rc) {
		return rc;
	}

	struct timespec now, set = {
		.tv_sec = (time_t)ts.seconds,
		.tv_nsec = (long)(((uint64_t)ts.fraction * NSEC_PER_SEC) >> 32),
	};

	sys_clock_gettime(SYS_CLOCK_REALTIME, &now);
	rc = sys_clock_settime(SYS_CLOCK_REALTIME, &set);
	if (rc) {
		return rc;
	}
	int64_t step_ms = ((int64_t)set.tv_sec - now.tv_sec) * 1000 +
			  (set.tv_nsec - now.tv_nsec) / 1000000;
	bool first = !synced;

	k_mutex_lock(&lock, K_FOREVER);
	synced = true;
	synced_at = set.tv_sec;
	strcpy(synced_from, from);
	k_mutex_unlock(&lock);
	if (first || step_ms > 1000 || step_ms < -1000) {
		char buf[40];

		clock_format(buf, sizeof(buf), set.tv_sec);
		LOG_INF("%s from %s%s", buf, from, first ? "" : " (stepped)");
	}
	if (first) {
		mqtt_ha_clock_changed();
	}
	return 0;
}

static void clock_thread(void *a, void *b, void *c)
{
	uint32_t retry = RETRY_MIN_S;

	for (;;) {
		while (!has_address()) {
			k_sem_take(&kick, K_SECONDS(5));
		}
		last_err = sync_once();
		if (last_err) {
			LOG_WRN("sync failed (%d), retry in %u s", last_err, retry);
		}
		k_sem_take(&kick, K_SECONDS(last_err ? retry : RESYNC_S));
		retry = last_err ? MIN(retry * 2, RETRY_MAX_S) : RETRY_MIN_S;
	}
}

K_THREAD_DEFINE(clock_tid, 3072, clock_thread, NULL, NULL, NULL, 10, 0, 0);

int clock_init(void)
{
	if (tz_parse(app_cfg.tz, &zone)) {
		LOG_WRN("app/tz \"%s\" invalid, using UTC", app_cfg.tz);
		tz_parse("UTC0", &zone);
	}
	return 0;
}

void clock_sync_now(void)
{
	k_sem_give(&kick);
}

int clock_set_server(const char *host)
{
	if (strlen(host) >= sizeof(app_cfg.ntp_server)) {
		return -EINVAL;
	}
	strcpy(app_cfg.ntp_server, host);
	clock_sync_now();
	return app_config_save("ntp", host);
}

int clock_set_tz(const char *s)
{
	struct tz z;

	if (strlen(s) >= sizeof(app_cfg.tz) || tz_parse(s, &z)) {
		return -EINVAL;
	}
	k_mutex_lock(&lock, K_FOREVER);
	strcpy(app_cfg.tz, s);
	zone = z;
	k_mutex_unlock(&lock);
	mqtt_ha_clock_changed();
	return app_config_save("tz", s);
}

/* Shell: clock | clock sync | clock server [host|-] | clock tz [TZ] */
static int cmd_clock(const struct shell *sh, size_t argc, char **argv)
{
	char buf[40], iso[32], from[64];
	int64_t t, at;

	if (clock_now(&t)) {
		shell_print(sh, "not synced%s", last_err ? "" : " yet");
		if (last_err) {
			shell_print(sh, "last attempt failed: %d", last_err);
		}
		return 0;
	}
	clock_format(buf, sizeof(buf), t);
	clock_iso(iso, sizeof(iso), t);
	shell_print(sh, "%s (UTC%s)", buf, iso + 19);
	k_mutex_lock(&lock, K_FOREVER);
	at = synced_at;
	strcpy(from, synced_from);
	k_mutex_unlock(&lock);
	clock_format(buf, sizeof(buf), at);
	shell_print(sh, "synced %s from %s, %s", buf, from, app_cfg.tz);
	return 0;
}

static int cmd_sync(const struct shell *sh, size_t argc, char **argv)
{
	clock_sync_now();
	shell_print(sh, "sync requested");
	return 0;
}

static int cmd_server(const struct shell *sh, size_t argc, char **argv)
{
	if (argc == 2) {
		int rc = clock_set_server(strcmp(argv[1], "-") ? argv[1] : "");

		if (rc) {
			shell_error(sh, "failed: %d", rc);
			return rc;
		}
	}
	struct net_if *iface = net_if_get_wifi_sta();
	char dhcp[NET_IPV4_ADDR_LEN] = "none";

	if (iface && !net_ipv4_is_addr_unspecified(&iface->config.dhcpv4.ntp_addr)) {
		net_addr_ntop(NET_AF_INET, &iface->config.dhcpv4.ntp_addr, dhcp, sizeof(dhcp));
	}
	shell_print(sh, "from DHCP: %s, then: %s", dhcp,
		    app_cfg.ntp_server[0] ? app_cfg.ntp_server : "none");
	return 0;
}

static int cmd_tz(const struct shell *sh, size_t argc, char **argv)
{
	if (argc == 2 && clock_set_tz(argv[1])) {
		shell_error(sh, "not a POSIX TZ string, e.g. CET-1CEST,M3.5.0,M10.5.0/3");
		return -EINVAL;
	}
	shell_print(sh, "%s", app_cfg.tz);
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(clock_cmds,
	SHELL_CMD(sync, NULL, "Sync now", cmd_sync),
	SHELL_CMD_ARG(server, NULL, "NTP server after DHCP's, stored: server [host|-]",
		      cmd_server, 1, 1),
	SHELL_CMD_ARG(tz, NULL, "Time zone (POSIX TZ), stored: tz [CET-1CEST,M3.5.0,M10.5.0/3]",
		      cmd_tz, 1, 1),
	SHELL_SUBCMD_SET_END);
SHELL_CMD_REGISTER(clock, &clock_cmds, "Wall clock (SNTP)", cmd_clock);
