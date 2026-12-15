/* SPDX-License-Identifier: Apache-2.0 */
/*
 * MQTT client + Home Assistant MQTT discovery.
 *
 *   <prefix>/<id>/status    online/offline (retained, LWT)
 *   <prefix>/<id>/meter     {"total":305.695200,"flow":6.20,"flowing":true,"revs":..,
 *                           "amp":..,"axis":"x","sensor":true,"rate":200,"skipped":0}
 *                           (retained): every 10 s while water runs, else every minute
 *   <prefix>/<id>/settings  {"lpr":0.100000,"min_amp":300} (retained)
 *   <prefix>/<id>/total/set    new reading in m³ from HA ("305.6952")
 *   <prefix>/<id>/lpr/set      litres per Revolution from HA
 *   <prefix>/<id>/min_amp/set  minimum swing from HA
 *   <prefix>/<id>/version  {"installed_version":..,"in_progress":..} (retained)
 *   <prefix>/<id>/update/install  "install" from HA: HTTP FOTA from app/fw_url
 *   <prefix>/latest        latest released version, published by HA (retained)
 *   <prefix>/<id>/restart  PRESS from HA: reboot
 *   <prefix>/<id>/diag     {"rssi":..,"ssid":..,"ip":..,"uptime":..,"reset":..,
 *                          "time":..,"synced":..}, on connect, every minute and
 *                          after the first time sync
 *   <discovery>/sensor/wmeter_<id>_{total,flow,amp,rate}/config     (retained)
 *   <discovery>/binary_sensor/wmeter_<id>_{flowing,sensor}/config  (retained)
 *   <discovery>/number/wmeter_<id>_{reading,lpr,min_amp}/config    (retained)
 *   <discovery>/sensor/wmeter_<id>_<key>/config   diagnostic sensors (retained)
 *   <discovery>/update/wmeter_<id>/config         firmware version (retained)
 *   <discovery>/button/wmeter_<id>_restart/config restart (retained)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/conn_mgr_monitor.h>
#include <zephyr/net/mqtt.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/socket.h>
#include <zephyr/random/random.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/app_version.h>
#include <zephyr/task_wdt/task_wdt.h>

#include "app.h"
#include "fixed.h"

LOG_MODULE_REGISTER(mqtt_ha, LOG_LEVEL_INF);

#define RETRY_DELAY K_SECONDS(5)
#define POLL_MS     1000
#define DIAG_MS     60000
/* Generous: DNS and TCP connect may block for tens of seconds. */
#define WDT_MS      300000
#define RELEASES    "https://github.com/grzegorz-grzeda/zephyr-water-meter/releases"

static struct mqtt_client client;
static uint8_t rx_buf[512];
static uint8_t tx_buf[1536];
static struct net_sockaddr_storage broker;
static struct mqtt_utf8 user, pass, will_msg;
static struct mqtt_topic will_topic;

static char t_base[64], t_status[96], t_meter[96], t_settings[96], t_diag[96];
static char t_total_set[104], t_lpr_set[104], t_min_amp_set[104];
static char t_version[96], t_restart[96], t_install[96];
static int wdt_ch = -1;
static char payload[1152];

static K_SEM_DEFINE(net_up, 0, 1);
static atomic_t online;
static atomic_t meter_dirty;
static atomic_t settings_dirty;
static atomic_t fota_pct = ATOMIC_INIT(-1);
static atomic_t version_dirty;
static atomic_t diag_dirty;
static bool connected, closed;
/* Planned restart (mqtt_ha_going_down): say offline, then stay down. */
static atomic_t going_down;
static atomic_t session_ready;
static K_SEM_DEFINE(down_done, 0, 1);
static k_tid_t mqtt_self;

static struct mqtt_utf8 utf8(const char *s)
{
	return (struct mqtt_utf8){.utf8 = (const uint8_t *)s, .size = strlen(s)};
}

static int publish(const char *topic, const char *msg, bool retain)
{
	struct mqtt_publish_param p = {
		.message.topic = {.topic = utf8(topic), .qos = MQTT_QOS_0_AT_MOST_ONCE},
		.message.payload = {.data = (uint8_t *)msg, .len = strlen(msg)},
		.message_id = sys_rand16_get(),
		.retain_flag = retain,
	};

	return mqtt_publish(&client, &p);
}

/* Offline first: a clean DISCONNECT suppresses the LWT, so HA would not know. */
static void say_offline(void)
{
	publish(t_status, "offline", true);
	mqtt_disconnect(&client, NULL);
	LOG_INF("told the broker: offline");
}

static int publish_meter(void)
{
	meter_json(payload, sizeof(payload));
	return publish(t_meter, payload, true);
}

static int publish_settings(void)
{
	meter_settings_json(payload, sizeof(payload));
	return publish(t_settings, payload, true);
}

/* "device" of every entity: the first one carries the details. */
static const char *device(bool full)
{
	static char dev[256];
	const char *id = app_device_id();

	if (full) {
		snprintf(dev, sizeof(dev),
			 "{\"identifiers\":[\"wmeter_%s\"],\"name\":\"Water meter %s\","
			 "\"model\":\"nanoESP32-C6 + QMC5883L\",\"sw_version\":\"%s\"}",
			 id, id, APP_VERSION_STRING);
	} else {
		snprintf(dev, sizeof(dev), "{\"identifiers\":[\"wmeter_%s\"]}", id);
	}
	return dev;
}

/* One entity: <discovery>/<component>/wmeter_<id>_<key>/config. `extra` ends with ','. */
static int publish_entity(const char *component, const char *key, const char *name,
			  const char *extra, const char *state_topic, const char *value,
			  bool full_device)
{
	const char *id = app_device_id();
	char topic[128], tmpl[64] = "";

	if (value) {
		snprintf(tmpl, sizeof(tmpl), "\"value_template\":\"{{ value_json.%s }}\",", value);
	}
	snprintf(topic, sizeof(topic), "%s/%s/wmeter_%s_%s/config", app_cfg.discovery_prefix,
		 component, id, key);
	snprintf(payload, sizeof(payload),
		 "{\"name\":\"%s\",\"unique_id\":\"wmeter_%s_%s\",%s"
		 "\"state_topic\":\"%s\",%s\"availability_topic\":\"%s\",\"device\":%s}",
		 name, id, key, extra, state_topic, tmpl, t_status, device(full_device));
	return publish(topic, payload, true);
}

static int publish_meter_discovery(void)
{
	char extra[256];
	int rc;

	rc = publish_entity("sensor", "total", "Water total",
			    "\"device_class\":\"water\",\"unit_of_measurement\":\"m³\","
			    "\"state_class\":\"total_increasing\",\"suggested_display_precision\":4,",
			    t_meter, "total", true);
	rc = rc ?: publish_entity("sensor", "flow", "Water flow",
				  "\"device_class\":\"volume_flow_rate\","
				  "\"unit_of_measurement\":\"L/min\",\"state_class\":\"measurement\","
				  "\"suggested_display_precision\":1,",
				  t_meter, "flow", false);
	rc = rc ?: publish_entity("binary_sensor", "flowing", "Water running",
				  "\"icon\":\"mdi:water\","
				  "\"value_template\":\"{{ 'ON' if value_json.flowing else 'OFF' }}\",",
				  t_meter, NULL, false);
	rc = rc ?: publish_entity("binary_sensor", "sensor", "Magnetometer",
				  "\"device_class\":\"problem\",\"entity_category\":\"diagnostic\","
				  "\"value_template\":\"{{ 'OFF' if value_json.sensor else 'ON' }}\",",
				  t_meter, NULL, false);
	rc = rc ?: publish_entity("sensor", "amp", "Magnet swing",
				  "\"icon\":\"mdi:sine-wave\",\"entity_category\":\"diagnostic\","
				  "\"state_class\":\"measurement\",",
				  t_meter, "amp", false);
	rc = rc ?: publish_entity("sensor", "rate", "Sample rate",
				  "\"unit_of_measurement\":\"Hz\",\"entity_category\":\"diagnostic\","
				  "\"state_class\":\"measurement\",",
				  t_meter, "rate", false);
	snprintf(extra, sizeof(extra),
		 "\"entity_category\":\"config\",\"icon\":\"mdi:counter\",\"mode\":\"box\","
		 "\"min\":0,\"max\":99999999,\"step\":0.0001,\"unit_of_measurement\":\"m³\","
		 "\"command_topic\":\"%s\",",
		 t_total_set);
	rc = rc ?: publish_entity("number", "reading", "Set reading", extra, t_meter, "total",
				  false);
	snprintf(extra, sizeof(extra),
		 "\"entity_category\":\"config\",\"icon\":\"mdi:rotate-right\",\"mode\":\"box\","
		 "\"min\":0.000001,\"max\":10,\"step\":0.000001,\"unit_of_measurement\":\"L\","
		 "\"command_topic\":\"%s\",",
		 t_lpr_set);
	rc = rc ?: publish_entity("number", "lpr", "Litres per revolution", extra, t_settings,
				  "lpr", false);
	snprintf(extra, sizeof(extra),
		 "\"entity_category\":\"config\",\"icon\":\"mdi:sine-wave\",\"mode\":\"box\","
		 "\"min\":0,\"max\":%d,\"step\":1,\"command_topic\":\"%s\",",
		 MIN_AMP_MAX, t_min_amp_set);
	rc = rc ?: publish_entity("number", "min_amp", "Minimum swing", extra, t_settings,
				  "min_amp", false);
	return rc;
}

/* Diagnostic sensors: a value from <base>/diag each, in the device's diagnostic list. */
static const struct {
	const char *key, *name, *extra;
} sensors[] = {
	{"rssi", "Wi-Fi signal",
	 "\"device_class\":\"signal_strength\",\"unit_of_measurement\":\"dBm\","
	 "\"state_class\":\"measurement\","},
	{"ssid", "Wi-Fi network", "\"icon\":\"mdi:wifi\","},
	{"ip", "IP address", "\"icon\":\"mdi:ip-network\","},
	{"uptime", "Uptime",
	 "\"device_class\":\"duration\",\"unit_of_measurement\":\"s\","},
	{"reset", "Last reset", "\"icon\":\"mdi:restart\","},
	/* null until the first sync: "None" leaves the sensor unknown */
	{"synced", "Last time sync", "\"device_class\":\"timestamp\","},
};

static int publish_sensor_discovery(int idx)
{
	char extra[192];

	snprintf(extra, sizeof(extra), "%s\"entity_category\":\"diagnostic\",", sensors[idx].extra);
	return publish_entity("sensor", sensors[idx].key, sensors[idx].name, extra, t_diag,
			      sensors[idx].key, false);
}

static int publish_diag(void)
{
	diag_json(payload, sizeof(payload));
	return publish(t_diag, payload, false);
}

static int publish_version(void)
{
	int pct = (int)atomic_get(&fota_pct);

	if (pct < 0) {
		snprintf(payload, sizeof(payload),
			 "{\"installed_version\":\"%s\",\"in_progress\":false}",
			 APP_VERSION_STRING);
	} else {
		snprintf(payload, sizeof(payload),
			 "{\"installed_version\":\"%s\",\"in_progress\":true,"
			 "\"update_percentage\":%d}", APP_VERSION_STRING, pct);
	}
	return publish(t_version, payload, true);
}

static int publish_update_discovery(void)
{
	const char *id = app_device_id();
	char topic[128];

	snprintf(topic, sizeof(topic), "%s/update/wmeter_%s/config", app_cfg.discovery_prefix,
		 id);
	snprintf(payload, sizeof(payload),
		 "{\"name\":\"Firmware\",\"unique_id\":\"wmeter_%s_fw\","
		 "\"entity_category\":\"diagnostic\",\"device_class\":\"firmware\","
		 "\"state_topic\":\"%s\",\"latest_version_topic\":\"%s/latest\","
		 "\"release_url\":\"" RELEASES "\",\"title\":\"zephyr-water-meter\","
		 "\"command_topic\":\"%s\",\"payload_install\":\"install\","
		 "\"availability_topic\":\"%s\",\"device\":%s}",
		 id, t_version, app_cfg.topic_prefix, t_install, t_status, device(false));
	int rc = publish(topic, payload, true);

	snprintf(topic, sizeof(topic), "%s/button/wmeter_%s_restart/config",
		 app_cfg.discovery_prefix, id);
	snprintf(payload, sizeof(payload),
		 "{\"name\":\"Restart\",\"unique_id\":\"wmeter_%s_restart\","
		 "\"entity_category\":\"config\",\"device_class\":\"restart\","
		 "\"command_topic\":\"%s\",\"availability_topic\":\"%s\",\"device\":%s}",
		 id, t_restart, t_status, device(false));
	return rc ?: publish(topic, payload, true);
}

static bool is_topic(const struct mqtt_utf8 *t, const char *want)
{
	return t->size == strlen(want) && !memcmp(t->utf8, want, t->size);
}

static void on_publish(struct mqtt_client *c, const struct mqtt_publish_param *p)
{
	static char buf[64];
	uint32_t len = p->message.payload.len;
	bool fits = len < sizeof(buf);
	/* Check the topic before reading the payload: both share rx_buf. */
	const struct mqtt_utf8 *t = &p->message.topic.topic;
	bool total = is_topic(t, t_total_set);
	bool lpr = is_topic(t, t_lpr_set);
	bool min_amp = is_topic(t, t_min_amp_set);
	bool restart = is_topic(t, t_restart);
	bool install = is_topic(t, t_install);

	/* Always drain the payload; keep it only if it fits. */
	for (uint32_t left = len; left > 0;) {
		uint32_t n = MIN(left, sizeof(buf) - 1);

		if (mqtt_readall_publish_payload(c, (uint8_t *)buf, n)) {
			return;
		}
		left -= n;
	}
	if (!fits) {
		return;
	}
	buf[len] = '\0';
	if (total) {
		uint64_t ul;

		if (meter_parse_m3(buf, &ul) == 0) {
			LOG_INF("reading set over MQTT: %s m³", buf);
			meter_set_total(ul);
		} else {
			LOG_WRN("bad reading");
		}
	} else if (lpr) {
		uint32_t ul;

		if (meter_parse_lpr(buf, &ul) || meter_set_lpr(ul)) {
			LOG_WRN("bad litres per revolution");
		}
	} else if (min_amp) {
		uint64_t n;

		/* HA sends "300" or "300.0" */
		if (fixed_parse(buf, 0, MIN_AMP_MAX, &n) || meter_set_min_amp((uint16_t)n)) {
			LOG_WRN("bad minimum swing");
		}
	} else if (install && !strcmp(buf, "install")) {
		LOG_INF("install requested over MQTT");
		if (fota_start(NULL)) {
			LOG_WRN("FOTA already running");
		}
	} else if (restart && !strcmp(buf, "PRESS")) {
		app_reboot("requested over MQTT");
	}
}

static void mqtt_evt(struct mqtt_client *c, const struct mqtt_evt *evt)
{
	switch (evt->type) {
	case MQTT_EVT_CONNACK:
		if (evt->result == 0) {
			connected = true;
		} else {
			LOG_WRN("broker refused: %d", evt->result);
			closed = true;
		}
		break;
	case MQTT_EVT_DISCONNECT:
		closed = true;
		break;
	case MQTT_EVT_PUBLISH:
		on_publish(c, &evt->param.publish);
		break;
	default:
		break;
	}
}

static int resolve(void)
{
	struct zsock_addrinfo hints = {.ai_family = NET_AF_INET, .ai_socktype = NET_SOCK_STREAM};
	struct zsock_addrinfo *res;
	char port[6];

	snprintf(port, sizeof(port), "%u", app_cfg.mqtt_port);
	int rc = zsock_getaddrinfo(app_cfg.mqtt_host, port, &hints, &res);

	if (rc) {
		LOG_WRN("can't resolve %s: %d", app_cfg.mqtt_host, rc);
		return -EHOSTUNREACH;
	}
	memcpy(&broker, res->ai_addr, MIN(res->ai_addrlen, sizeof(broker)));
	zsock_freeaddrinfo(res);
	return 0;
}

static int connect_broker(void)
{
	static char client_id[32];

	snprintf(client_id, sizeof(client_id), "wmeter-%s", app_device_id());
	mqtt_client_init(&client);
	client.broker = &broker;
	client.evt_cb = mqtt_evt;
	client.client_id = utf8(client_id);
	client.protocol_version = MQTT_VERSION_3_1_1;
	client.transport.type = MQTT_TRANSPORT_NON_SECURE;
	client.rx_buf = rx_buf;
	client.rx_buf_size = sizeof(rx_buf);
	client.tx_buf = tx_buf;
	client.tx_buf_size = sizeof(tx_buf);
	client.clean_session = 1;
	if (app_cfg.mqtt_user[0]) {
		user = utf8(app_cfg.mqtt_user);
		client.user_name = &user;
	}
	if (app_cfg.mqtt_pass[0]) {
		pass = utf8(app_cfg.mqtt_pass);
		client.password = &pass;
	}
	will_topic = (struct mqtt_topic){.topic = utf8(t_status), .qos = MQTT_QOS_0_AT_MOST_ONCE};
	will_msg = utf8("offline");
	client.will_topic = &will_topic;
	client.will_message = &will_msg;
	client.will_retain = 1;

	connected = false;
	closed = false;
	return mqtt_connect(&client);
}

static int on_connected(void)
{
	struct mqtt_topic subs[] = {
		{.topic = utf8(t_total_set), .qos = MQTT_QOS_0_AT_MOST_ONCE},
		{.topic = utf8(t_lpr_set), .qos = MQTT_QOS_0_AT_MOST_ONCE},
		{.topic = utf8(t_min_amp_set), .qos = MQTT_QOS_0_AT_MOST_ONCE},
		{.topic = utf8(t_restart), .qos = MQTT_QOS_0_AT_MOST_ONCE},
		{.topic = utf8(t_install), .qos = MQTT_QOS_0_AT_MOST_ONCE},
	};
	struct mqtt_subscription_list list = {
		.list = subs, .list_count = ARRAY_SIZE(subs), .message_id = 1};
	int rc = mqtt_subscribe(&client, &list);

	rc = rc ?: publish_meter_discovery();
	rc = rc ?: publish_update_discovery();
	for (int i = 0; rc == 0 && i < ARRAY_SIZE(sensors); i++) {
		rc = publish_sensor_discovery(i);
	}
	rc = rc ?: publish(t_status, "online", true);
	rc = rc ?: publish_diag();
	rc = rc ?: publish_version();
	atomic_clear(&meter_dirty);
	atomic_clear(&settings_dirty);
	rc = rc ?: publish_meter();
	rc = rc ?: publish_settings();
	return rc;
}

static void session(void)
{
	struct zsock_pollfd fd = {.events = ZSOCK_POLLIN};
	bool ready = false;
	int64_t next_diag = 0;

	while (!closed && atomic_get(&online)) {
		task_wdt_feed(wdt_ch);
		fd.fd = client.transport.tcp.sock;
		int ka = mqtt_keepalive_time_left(&client);
		int n = zsock_poll(&fd, 1, ka >= 0 ? MIN(POLL_MS, ka) : POLL_MS);
		int rc = 0;

		if (n > 0) {
			rc = mqtt_input(&client);
		}
		if (rc == 0 && !closed) {
			rc = mqtt_live(&client);
			rc = rc == -EAGAIN ? 0 : rc;
		}
		if (rc == 0 && connected && !ready) {
			LOG_INF("connected to %s:%u", app_cfg.mqtt_host, app_cfg.mqtt_port);
			rc = on_connected();
			ready = true;
			atomic_set(&session_ready, 1);
			if (rc == 0) {
				health_image_ok();
			}
			next_diag = k_uptime_get() + DIAG_MS;
		}
		if (rc == 0 && ready &&
		    (k_uptime_get() >= next_diag || atomic_cas(&diag_dirty, 1, 0))) {
			rc = publish_diag();
			next_diag += DIAG_MS;
		}
		if (rc == 0 && ready && atomic_cas(&version_dirty, 1, 0)) {
			rc = publish_version();
		}
		if (rc == 0 && ready && atomic_cas(&meter_dirty, 1, 0)) {
			rc = publish_meter();
		}
		if (rc == 0 && ready && atomic_cas(&settings_dirty, 1, 0)) {
			rc = publish_settings();
		}
		if (ready && atomic_get(&going_down)) {
			say_offline();
			k_sem_give(&down_done);
			break;
		}
		if (rc) {
			LOG_WRN("connection error: %d", rc);
			break;
		}
	}
	atomic_clear(&session_ready);
}

static void mqtt_thread(void)
{
	mqtt_self = k_current_get();
	snprintf(t_base, sizeof(t_base), "%s/%s", app_cfg.topic_prefix, app_device_id());
	snprintf(t_status, sizeof(t_status), "%s/status", t_base);
	snprintf(t_meter, sizeof(t_meter), "%s/meter", t_base);
	snprintf(t_settings, sizeof(t_settings), "%s/settings", t_base);
	snprintf(t_total_set, sizeof(t_total_set), "%s/total/set", t_base);
	snprintf(t_lpr_set, sizeof(t_lpr_set), "%s/lpr/set", t_base);
	snprintf(t_min_amp_set, sizeof(t_min_amp_set), "%s/min_amp/set", t_base);
	snprintf(t_diag, sizeof(t_diag), "%s/diag", t_base);
	snprintf(t_version, sizeof(t_version), "%s/version", t_base);
	snprintf(t_restart, sizeof(t_restart), "%s/restart", t_base);
	snprintf(t_install, sizeof(t_install), "%s/update/install", t_base);
	wdt_ch = health_wdt_add(WDT_MS, "mqtt");

	for (;;) {
		task_wdt_feed(wdt_ch);
		if (atomic_get(&going_down)) {
			k_sleep(K_SECONDS(1)); /* the reboot is coming */
			continue;
		}
		if (!atomic_get(&online)) {
			k_sem_take(&net_up, K_SECONDS(60));
			continue;
		}
		if (resolve() == 0 && connect_broker() == 0) {
			session();
			mqtt_abort(&client);
			LOG_INF("disconnected");
		}
		k_sleep(RETRY_DELAY);
	}
}

K_THREAD_DEFINE(mqtt_tid, 4096, mqtt_thread, NULL, NULL, NULL, 7, 0, SYS_FOREVER_MS);

static struct net_mgmt_event_callback l4_cb;

static void l4_event(struct net_mgmt_event_callback *cb, uint64_t event, struct net_if *iface)
{
	if (event == NET_EVENT_L4_CONNECTED) {
		LOG_INF("network up");
		atomic_set(&online, 1);
		k_sem_give(&net_up);
	} else if (event == NET_EVENT_L4_DISCONNECTED) {
		LOG_INF("network down");
		atomic_set(&online, 0);
	}
}

void mqtt_ha_fota_progress(int pct)
{
	atomic_set(&fota_pct, pct);
	atomic_set(&version_dirty, 1);
}

void mqtt_ha_start(void)
{
	net_mgmt_init_event_callback(&l4_cb, l4_event,
				     NET_EVENT_L4_CONNECTED | NET_EVENT_L4_DISCONNECTED);
	net_mgmt_add_event_callback(&l4_cb);
	conn_mgr_mon_resend_status();
	k_thread_start(mqtt_tid);
}

void mqtt_ha_settings_changed(void)
{
	atomic_set(&settings_dirty, 1);
}

void mqtt_ha_meter_changed(void)
{
	atomic_set(&meter_dirty, 1);
}

void mqtt_ha_going_down(void)
{
	bool up = atomic_get(&session_ready);

	atomic_set(&going_down, 1);
	if (!up) {
		return;
	}
	if (k_current_get() == mqtt_self) {
		say_offline(); /* from a command handled on the MQTT thread */
		return;
	}
	k_sem_take(&down_done, K_SECONDS(3));
}

void mqtt_ha_clock_changed(void)
{
	atomic_set(&diag_dirty, 1);
}
