---
id: ISSUE-0004
type: issue
title: Secure boot and flash encryption on a spare board
status: ready
spec: SPEC-0002
group: security
depends_on: [ISSUE-0002]
related: [ADR-0001]
created: 2026-12-15
updated: 2026-12-15
---

# ISSUE-0004: Secure boot and flash encryption on a spare board

Protect the stored secrets and the boot chain with the ESP32-C6's hardware features.

## Acceptance criteria

- [ ] Procedure written and run on a spare board (never on the two boards in use without the owner's go-ahead: eFuses cannot be undone).
- [ ] With encryption on, a flash dump shows no readable Wi-Fi or MQTT credentials.
- [ ] FOTA and rollback still work.

## Test plan

`esptool read-flash` before and after; FOTA round trip.

## Notes for the agent

Check Zephyr's and Espressif's support for secure boot v2 with MCUboot on ESP32-C6 first; record findings in `docs/domain/`.

## Out of scope

Production key ceremony.
