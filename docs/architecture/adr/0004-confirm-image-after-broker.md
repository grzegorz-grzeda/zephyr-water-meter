---
id: ADR-0004
type: adr
title: Confirm a new image only after it reaches the MQTT broker
status: done
group: firmware
related: [arch/overview]
created: 2026-12-08
updated: 2026-12-08
source: inherited from zephyr-ha-led (decided in development (v0.7.0))
---

# ADR-0004: Confirm a new image only after it reaches the MQTT broker

## Context

An image that boots but cannot reach the network would otherwise be confirmed at boot and stay forever, with no remote way back.

## Decision

`health.c` confirms a test image (`boot_write_img_confirmed`) only after the first MQTT connection. Without one within 5 min it reboots and MCUboot reverts to the previous image.

## Consequences

- A broker outage during an update rolls the update back; retry later.
- Any change that breaks MQTT is caught by the rollback, not by the user.
