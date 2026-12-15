---
id: ISSUE-0003
type: issue
title: TLS for MQTT and the configuration page, per-device MQTT identity
status: ready
spec: SPEC-0002
group: security
related: [ADR-0003]
created: 2026-12-15
updated: 2026-12-15
---

# ISSUE-0003: TLS for MQTT and the configuration page, per-device MQTT identity

Encrypt the LAN traffic that carries secrets, and stop sharing one MQTT account between boards.

## Acceptance criteria

- [ ] MQTT over TLS (port 8883) against the owner's Mosquitto with its CA; plain MQTT only if configured.
- [ ] Each board has its own MQTT user (or client certificate) and the broker ACL limits it to its own topics.
- [ ] The configuration page is served over HTTPS, or the admin password never crosses the LAN in clear text.
- [ ] RAM and flash stay within budget with Wi-Fi, HTTP server and TLS active.

## Test plan

Broker with TLS on the owner's network; packet capture shows no clear-text credentials.

## Notes for the agent

- Certificate validity needs the time: since 0.15.0 `clock_now()` gives it after the first SNTP sync (`-EAGAIN` before). Decide what TLS does before that sync (wait, or skip the validity check only).

Broker changes are in `~/projects/home-network` (ticket on the Mosquitto ACL). The owner enters all credentials.

## Out of scope

Cloud brokers.
