---
id: ADR-0003
type: adr
title: Setup access point and who may use the configuration page
status: done
group: firmware
related: [arch/overview]
created: 2026-12-08
updated: 2026-12-08
source: inherited from zephyr-ha-led (decided in development (v0.10.0, v0.11.1))
---

# ADR-0003: Setup access point and who may use the configuration page

## Context

A fresh or factory-reset board needs Wi-Fi and MQTT credentials without a USB cable, and the owner wants every setting on a web page later. The page holds secrets and changes the firmware URL, so it is a way in.

## Decision

- No stored Wi-Fi network → setup mode: an **open** AP `wmeter-<last 6 of the device ID>`, DHCP, catch-all DNS (captive portal), reboot after 15 min without a save. A WPA2 AP was rejected: its password would need a label or a cable.
- The page is open **only to clients on the setup AP** (`192.168.4.0/24`). On the home network it needs the admin password (HTTP Basic, user `admin`), and it is off until one is set.
- Saving needs the per-boot CSRF token and, from a browser, an `Origin`/`Referer` equal to the device; five wrong passwords pause logins for a minute; responses forbid framing and caching. Passwords are write-only.

## Consequences

- Anyone in radio range can claim a board while it is in setup mode: set it up right away.
- Plain HTTP: the admin password crosses the LAN in clear text until ISSUE-0003.
- Scripts must send the token and an origin (see `scripts/web_form.py`).
