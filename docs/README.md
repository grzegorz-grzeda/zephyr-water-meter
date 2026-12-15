---
id: docs/index
type: topic
title: Documentation index
status: ready
created: 2026-12-15
updated: 2026-12-15
---

# Documentation index

Start with [CLAUDE.md](../CLAUDE.md) (project profile, rules), then [agents/development.md](agents/development.md). User docs: [README.md](../README.md).

## Agent guides

| id | title | status | one line |
|---|---|---|---|
| [agent/development](agents/development.md) | Build, flash, test and release on real boards | ready | Commands, hardware checks, release |

## Architecture

| id | title | status | one line |
|---|---|---|---|
| [arch/overview](architecture/overview.md) | Firmware architecture | ready | Flash layout, modules, threads, interfaces, security model |
| [ADR-0001](architecture/adr/0001-mcuboot-swap-offset-no-downgrade.md) | MCUboot with swap using offset and downgrade prevention | done | Inherited from zephyr-ha-led |
| [ADR-0002](architecture/adr/0002-http-fota-from-home-assistant.md) | Firmware updates over HTTP from Home Assistant | done | Inherited from zephyr-ha-led |
| [ADR-0003](architecture/adr/0003-setup-ap-and-configuration-page-access.md) | Setup access point and who may use the configuration page | done | Inherited from zephyr-ha-led |
| [ADR-0004](architecture/adr/0004-confirm-image-after-broker.md) | Confirm a new image after the broker | done | Inherited from zephyr-ha-led |

## Specs

| id | title | status | one line |
|---|---|---|---|
| [SPEC-0001](specs/0001-water-meter-firmware.md) | Water meter reader on the zled platform | ready | Sensor, counting, reading, HA entities |
| [SPEC-0002](specs/0002-production-readiness-baseline.md) | Production readiness baseline | ready | Keys, TLS, secure boot, SMP auth |

## Issues

| id | title | spec | status |
|---|---|---|---|
| [ISSUE-0001](issues/0001-hardware-bring-up.md) | Bring-up at the meter, calibration, Energy dashboard | SPEC-0001 | ready |
| [ISSUE-0002](issues/0002-own-signing-key.md) | Own signing keys instead of MCUboot's development key | SPEC-0002 | ready |
| [ISSUE-0003](issues/0003-tls-and-device-identity.md) | TLS for MQTT and the configuration page, per-device MQTT identity | SPEC-0002 | ready |
| [ISSUE-0004](issues/0004-secure-boot-flash-encryption.md) | Secure boot and flash encryption on a spare board | SPEC-0002 | ready |
| [ISSUE-0005](issues/0005-authenticated-image-upload.md) | No unauthenticated image upload over SMP | SPEC-0002 | ready |
