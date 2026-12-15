---
id: ADR-0002
type: adr
title: Firmware updates over HTTP from Home Assistant
status: done
group: firmware
related: [arch/overview]
created: 2026-12-08
updated: 2026-12-08
source: inherited from zephyr-ha-led (decided in development (v0.8.0))
---

# ADR-0002: Firmware updates over HTTP from Home Assistant

## Context

Home Assistant shows an update entity and an **Install** button. The device could fetch releases straight from GitHub over HTTPS, but that needs the CA chain in firmware, and GitHub moves CAs; a stale chain bricks updates in the field.

## Decision

HA downloads the release asset into `/config/www/wmeter/` (Downloader integration, automation in `README.md`); **Install** sends `install` on MQTT and the device fetches `app/fw_url` over plain HTTP on the LAN, writes slot 1, test-boots and confirms after reaching the broker (ADR-0004). Integrity comes from the MCUboot signature, not from the transport.

## Consequences

- No CA bundle and no TLS in the FOTA path; works offline once HA has the file.
- Anyone who can serve that URL can offer an image, so the signing key matters (ISSUE-0001).
- One image for every board, so one file in `/local/wmeter/`.
