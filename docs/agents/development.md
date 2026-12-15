---
id: agent/development
type: agent
title: Build, flash, test and release on real boards
status: ready
group: workflow
related: [arch/overview, SPEC-0001, ISSUE-0001]
created: 2026-12-15
updated: 2026-12-15
source: zephyr-ha-led agent/development, adapted
---

# Build, flash, test and release on real boards

Unit tests (`tests/unit`, ASan + UBSan) cover counting, volume math, form checks, the FOTA header and time zones. The sensor, Wi-Fi, MQTT and HTTP serving need the hardware checks below. Platform checks (page access, CSRF, setup mode, restart watch, token buttons, SMP settings, watchdog, downgrade prevention, mDNS) are the same as zephyr-ha-led's `docs/agents/development.md`, with `wmeter` for `zled` and `/api/meter` (GET only) for `/api/light`.

## Environment

- West T2 workspace `~/zephyrproject`, venv `~/zephyrproject/.venv`, SDK `~/zephyr-sdk-1.0.1`.
- Zephyr pinned in `west.yml`, the same commit as zephyr-ha-led.
- Tools in the venv: `esptool`, `smpmgr`, `imgtool`, `pyserial`.

## Commands

```bash
cd ~/zephyrproject && source .venv/bin/activate && export ZEPHYR_SDK_INSTALL_DIR=~/zephyr-sdk-1.0.1
west build -p -b esp32c6_devkitc/esp32c6/hpcore --sysbuild apps/zephyr-water-meter -d apps/zephyr-water-meter/build
esptool --port /dev/ttyACM0 read-mac          # not a zled board (404cca57c89c, 404cca57ca3c)
west flash -d apps/zephyr-water-meter/build
python3 apps/zephyr-water-meter/scripts/console.py --reset --wait 15 "meter" "diag"
west twister -T apps/zephyr-water-meter/tests -p native_sim/native/64
```

## Boards

None yet. Add a row (device ID, MAC, home-network Node, sensor place) when one is flashed.

## Verifying on hardware

- **Boot**: log shows `zephyr-water-meter <version>`, `reading <m³> m³`, `QMC5883L found, sampling at 200 Hz`, `wifi_auto: connected`, `mqtt_ha: connected`.
- **Sampling**: `meter` shows `"sensor":true`, `"rate"` 199-201, `"skipped":0` after a minute. Unplug the sensor: within a second `QMC5883L lost`, HA's Magnetometer problem turns on; plug it back: found again within 10 s.
- **Counting**: water running → `revs` rises, `"flowing":true`, MQTT `meter` every 10 s; tap closed → one more `meter` with flow 0, then every minute. 10 min without water: `revs` unchanged.
- **Reading kept**: note `meter`, `kernel reboot cold` from the shell (not planned: may lose up to a minute) vs HA **Restart** (planned: `app_reboot` stores first, nothing lost). After HA **Install** the reading is the same.
- **Set reading**: HA Set reading, the page's Meter tab and `meter set` each change Water total at once; a bad value (`1.0000001`, `-1`, `abc`) is refused and logged.
- **Calibration**: `meter cal start`, then `meter cal end 10` after 10 L; `meter cal end 10` with no Revolutions is refused.

## Release

1. Bump `VERSION` (SemVer contract in `CLAUDE.md`), add the `CHANGELOG.md` section.
2. Build and verify on the board.
3. Commit to `main`, `git tag vX.Y.Z`, push both. CI checks the tag against `VERSION`, builds, makes the SBOM and publishes the release.
4. Update the owner's network docs (`~/projects/home-network`): the version on `iot-14`, rebuild its site.
