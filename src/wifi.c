/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Auto-connect: on boot, and after any disconnect or failed attempt, ask
 * Zephyr's Wi-Fi management to connect to the stored networks
 * (`wifi cred add ...`). DHCP starts by itself once associated.
 */
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/wifi_mgmt.h>
#include <zephyr/net/wifi_credentials.h>

#include "app.h"

LOG_MODULE_REGISTER(wifi_auto, LOG_LEVEL_INF);

#define RETRY_DELAY K_SECONDS(10)

static struct net_mgmt_event_callback wifi_cb;
static void connect_handler(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(connect_work, connect_handler);

static void connect_handler(struct k_work *work)
{
	struct net_if *iface = net_if_get_wifi_sta();

	if (wifi_credentials_is_empty()) {
		LOG_INF("no stored network: setup mode (or shell: wifi cred add ...)");
		provision_start();
		return;
	}
	if (net_mgmt(NET_REQUEST_WIFI_CONNECT_STORED, iface, NULL, 0)) {
		LOG_WRN("connect request failed, retrying");
		k_work_reschedule(&connect_work, RETRY_DELAY);
	}
}

static void wifi_event(struct net_mgmt_event_callback *cb, uint64_t event, struct net_if *iface)
{
	const struct wifi_status *status = cb->info;

	switch (event) {
	case NET_EVENT_WIFI_CONNECT_RESULT:
		if (status->status) {
			LOG_WRN("connect failed (%d), retrying", status->status);
			k_work_reschedule(&connect_work, RETRY_DELAY);
		} else {
			LOG_INF("connected");
		}
		break;
	case NET_EVENT_WIFI_DISCONNECT_RESULT:
		LOG_INF("disconnected, reconnecting");
		k_work_reschedule(&connect_work, RETRY_DELAY);
		break;
	default:
		break;
	}
}

void wifi_start(void)
{
	net_mgmt_init_event_callback(&wifi_cb, wifi_event,
				     NET_EVENT_WIFI_CONNECT_RESULT |
					     NET_EVENT_WIFI_DISCONNECT_RESULT);
	net_mgmt_add_event_callback(&wifi_cb);
	k_work_reschedule(&connect_work, K_SECONDS(1));
}
