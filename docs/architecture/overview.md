---
id: arch/overview
type: architecture
title: Firmware architecture
status: ready
group: firmware
related: [SPEC-0001, ADR-0001, ADR-0002, ADR-0003, ADR-0004, agent/development]
created: 2026-12-15
updated: 2026-12-15
source: code at v0.1.0
---

# Firmware architecture

One Zephyr application on an ESP32-C6, booted by MCUboot. It samples a QMC5883L magnetometer next to a water meter, counts the Revolutions of the meter's coupling magnet, keeps the reading, talks to Home Assistant over MQTT and serves a configuration page. Runtime configuration and the reading live in the settings (NVS) partition, so one image fits every board. The platform (Wi-Fi, setup AP, page, MQTT, FOTA, SMP, watchdog, clock) is zephyr-ha-led v0.20.1's.

## Flash layout (8 MB part, Zephyr's 4 MB default table)

| Offset | Size | Partition |
|---|---|---|
| `0x000000` | 64 KB | MCUboot (USB flashing only) |
| `0x020000` | 1792 KB | image-0: running app |
| `0x1e0000` | 1792 KB | image-1: FOTA download slot |
| `0x3b0000` | 192 KB | storage: settings (NVS): Wi-Fi credentials, `app/*`, `state/total` |

## Modules

| File | Role |
|---|---|
| `main.c` | Boot order: config → settings load (reading included) → diag → health → meter → clock → button → Wi-Fi → web → MQTT |
| `meter.c` | QMC5883L over I2C0 (no Zephyr driver), DRDY interrupt, sampling thread, reading and its saving, flow window, `meter` shell |
| `counter.c` | Revolution counting from samples; unit-tested |
| `fixed.c` | m³ / litres as text ↔ µL, flow, calibration; unit-tested |
| `config.c` | `app/*` settings → `app_cfg`; defaults from `Kconfig` |
| `button.c` | BOOT: short press publishes, 10 s factory reset |
| `wifi.c`, `provision.c` | Stored network, else setup AP `wmeter-<id>` (ADR-0003) |
| `web.c` | Configuration page, `/api/meter` (bearer token), `/alive` |
| `form.c` | Form parsing, CSRF and Origin checks; unit-tested |
| `mqtt_ha.c` | MQTT client thread, HA discovery, commands, diagnostics, update entity |
| `fota.c`, `fota_image.c` | HTTP download into image-1, header and version check (ADR-0002) |
| `health.c` | Task watchdog, image confirmation after the broker (ADR-0004), `app_reboot()` |
| `smp_hooks.c` | SMP `os reset` says offline first; settings writes of non-secret keys only |
| `clock.c`, `tz.c` | SNTP, POSIX TZ |
| `diag.c` | Reset cause, link data |

## Threads and timing

- Meter thread, priority 5 (above MQTT at 7 and the work queue): waits for DRDY (10 ms timeout), reads 7 bytes over I2C at 400 kHz (~0.2 ms), feeds the counter. 200 samples/s; `rate` and `skipped` in the meter JSON show if it falls behind. Watchdog 2 s.
- System work queue: 1 s meter tick (flow window, publish trigger, save once a minute when changed), button. Watchdog 10 s.
- MQTT thread (watchdog 300 s), FOTA thread, HTTP server thread, captive DNS (setup mode only), clock thread, shell.

## Interfaces (the SemVer contract)

- Settings keys: `app/host`, `port`, `user`, `pass`, `prefix`, `discovery`, `lpr` (µL), `min_amp`, `api_token`, `fw_url`, `ntp`, `tz`, `admin`; `state/total` (uint64 µL, raw bytes); Wi-Fi credentials.
- MQTT topics under `<prefix>/<device id>/` and discovery `<discovery>/<component>/wmeter_<device id>_<key>/config`; table in `README.md`.
- Configuration page field names; `/api/meter` JSON.

## Security model

As zephyr-ha-led; gaps tracked in SPEC-0002.

| Asset | Protection today | Gap |
|---|---|---|
| Firmware integrity | MCUboot signature check, downgrade prevention | public development key (ISSUE-0002) |
| Stored secrets | none (plain NVS) | flash encryption, secure boot (ISSUE-0004) |
| Configuration page | HTTP Basic + login pause; CSRF token + Origin check; open only to setup-AP clients | plain HTTP on the LAN (ISSUE-0003) |
| MQTT | username/password; anyone with write on `wmeter/<id>/total/set` can change the reading | plain TCP (ISSUE-0003); ACL on the broker |
| SMP (UDP 1337) | none | anyone on the LAN can upload an image (still signature-checked) (ISSUE-0005) |
| Setup AP | open, 15 min, only without stored Wi-Fi | anyone nearby can configure a fresh device |
