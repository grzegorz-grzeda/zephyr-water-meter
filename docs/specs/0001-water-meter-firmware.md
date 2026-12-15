---
id: SPEC-0001
type: spec
title: Water meter reader on the zled platform
status: ready
group: firmware
related: [arch/overview, SPEC-0002, ADR-0001, ADR-0002, ADR-0003, ADR-0004]
created: 2026-12-15
updated: 2026-12-15
source: owner, 2026-12-15 (home-network spec 11)
---

# SPEC-0001: Water meter reader on the zled platform

Read a mechanical cold water meter (B Meters GSD8, single-jet, dry dial, no radio or pulse output) into Home Assistant, on the same board and platform as [zephyr-ha-led](https://github.com/grzegorz-grzeda/zephyr-ha-led): Wi-Fi with a setup AP, configuration page, MQTT with HA discovery, MCUboot, SMP and HTTP FOTA.

## Problem

The meter has no output. Its impeller drives the dial through a magnetic coupling, so a magnetometer on the outside of the body sees a magnet spin with the water. The meter and its seal must not be touched.

## Goals / Non-goals

Goals: the reading in HA's Energy dashboard, current flow, a reading that can be set from the dial, calibration without a PC.

Non-goals: battery backup (the owner dropped it 2026-12-15: a power cut loses at most the last minute of counting), a display, leak alerts on the device (HA automations do that), hot water, more than one meter per board.

## Decisions (owner, 2026-12-15)

- Board: MuseLab nanoESP32-C6, as zled. One image for every board.
- Sensor: QMC5883L (GY-271 module) on I2C0, SDA GPIO6, SCL GPIO7 (the board's defaults), 400 kHz, address 0x0d; DRDY on GPIO18. 200 Hz, range 2 G, OSR 512. Read directly over I2C (Zephyr has no QMC5883L driver).
- Counting (`counter.c`, unit-tested): per-axis envelope relaxing over ~20 s, count on the axis with the largest swing (switch at 1.5x), Schmitt trigger at a quarter of the swing, one Revolution per rising crossing, nothing below `app/min_amp`.
- Volume: `app/lpr`, µL per Revolution (1 µL .. 10 L), from a calibration (`meter cal start`, draw a known volume, `meter cal end <litres>`) or typed in. The reading in µL (uint64), `state/total`, written once a minute while it changes and before every planned restart.
- Flow: volume of the last 10 s in L/min. MQTT `meter` every 10 s while water runs, once when it stops, every minute otherwise.
- Names: hostname `wmeter-<mac>`, setup AP `wmeter-<last 6>`, topic prefix `wmeter`, unique IDs `wmeter_<id>_<key>`, FOTA file `/local/wmeter/zephyr-water-meter.signed.bin`.
- HA entities: Water total (m³, `total_increasing`), Water flow (L/min), Water running, Magnetometer (problem), Magnet swing, Sample rate, Set reading, Litres per revolution, Minimum swing, Firmware (update), Restart, Wi-Fi and uptime diagnostics.
- HTTP API: `GET /api/meter` with the bearer token (read only).
- Platform code is a copy of zephyr-ha-led v0.20.1 (Wi-Fi, setup AP, page, MQTT client, FOTA, SMP hooks, watchdog, clock); LED, relay and climate code removed.

## Requirements

- Counts at full flow (Q3 4 m³/h) without missing Revolutions: at least 4 samples per Revolution.
- Zero counts over 10 min with no water.
- A bucket test of 10 L within ±2 % at slow, medium and full flow.
- After a week, HA total vs the dial within 0.01 m³.
- Restart, FOTA and Wi-Fi loss keep the reading (FOTA and restarts lose nothing; a power cut at most a minute).

## Acceptance criteria

- [ ] ISSUE-0001 done (bring-up on hardware, calibration, Energy dashboard).
- [x] Unit tests for counting and volume math pass in CI.

## Risks / Open questions

- Whether this GSD8 gives a usable swing outside the body, and where the sensor goes (ISSUE-0001).
- Revolutions per second at full flow (Nyquist at 200 Hz: below ~50 /s).
- The first half Revolution after a long idle may go uncounted while the envelope grows; calibration absorbs it, the weekly dial check shows whether it matters.
