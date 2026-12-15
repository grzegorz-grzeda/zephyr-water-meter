# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project profile
- Type: iot
- Git: main-direct; default branch `main`
- Commit target: main
- SemVer contract: breaking (MAJOR) = a change that makes a device lose or misread its stored configuration or reading (settings keys and value formats under `app/`, `state/total` in µL, Wi-Fi credentials), renames MQTT topics or Home Assistant entity `unique_id`s, changes the flash partition layout or the MCUboot mode, or needs a bootloader re-flash over USB. New settings, topics, entities, shell commands, page fields = MINOR. Fixes = PATCH.
- Commercial: internal (public showcase on GitHub, Apache-2.0); not sold
- Compliance: GDPR no (no personal data; water use of one household, Wi-Fi/MQTT secrets). CRA: not placed on the EU market today; the gap list is SPEC-0002
- Docs language: English (talk to the owner in Polish)
- Platform: copied from [zephyr-ha-led](https://github.com/grzegorz-grzeda/zephyr-ha-led) v0.20.1 (`~/zephyrproject/apps/zephyr-ha-led`). A platform fix there (Wi-Fi, page, MQTT client, FOTA, SMP, watchdog, clock) likely applies here too: check both.

## Commands

Workspace: `~/zephyrproject` (west T2, this app at `apps/zephyr-water-meter`). Every command from `~/zephyrproject`:

```bash
source .venv/bin/activate
export ZEPHYR_SDK_INSTALL_DIR=~/zephyr-sdk-1.0.1
west build -p -b esp32c6_devkitc/esp32c6/hpcore --sysbuild apps/zephyr-water-meter -d apps/zephyr-water-meter/build   # pristine build
west build -d apps/zephyr-water-meter/build                                                                            # incremental
west flash -d apps/zephyr-water-meter/build          # USB: MCUboot + app, settings kept
python3 apps/zephyr-water-meter/scripts/console.py --wait 3 "meter" "diag"   # shell over USB serial
```

- Tests: `west twister -T apps/zephyr-water-meter/tests -p native_sim/native/64` runs `tests/unit` (ztest, ASan + UBSan), also in CI; a release needs it green. Pure logic lives in files with no kernel calls (`counter.c`, `fixed.c`, `tz.c`, `form.c`, `fota_image.c`); put new logic there and add a test with every change. The sensor, Wi-Fi, MQTT and HTTP serving need hardware checks: `docs/agents/development.md`.
- Lint: none configured; Zephyr style (tabs, 100 columns) as in `src/`.
- FOTA without USB: HA **Install** (HTTP from HA `/local/wmeter/`), or `smpmgr --ip <ip> --timeout 15 --mtu 512 image upload ...`.
- Release: bump `VERSION`, add the `CHANGELOG.md` section, commit, `git tag vX.Y.Z && git push origin main vX.Y.Z`. CI builds, makes the SBOM and publishes the GitHub release.

## Architecture

Zephyr app for the MuseLab nanoESP32-C6 (ESP32-C6, 8 MB flash), MCUboot (swap using offset) via sysbuild. One module per concern in `src/`, all sharing `app.h`:

- `meter.c` QMC5883L on I2C0 (SDA GPIO6, SCL GPIO7, 0x0d), DRDY GPIO18, 200 Hz on its own thread (priority 5, watchdog 2 s); samples → `counter.c` → Revolutions → `app/lpr` µL each onto the reading. Reading in `state/total` (µL, uint64), saved once a minute while it changes and in `app_reboot()`. Flow over a 10 s window. Shell `meter` (set, lpr, minamp, cal, raw).
- `counter.c` Revolution counting (envelope, axis choice, Schmitt trigger); `fixed.c` m³/litre text ↔ µL, flow, calibration. Both unit-tested.
- `config.c` settings `app/*` → `struct app_config app_cfg` (strings in NVS, no NUL).
- `wifi.c`, `provision.c` (setup AP `wmeter-<last 6>`), `web.c` (page on port 80: Status, Wi-Fi, MQTT, Meter, Time, Firmware, Access; `GET /api/meter` with the bearer token), `mqtt_ha.c` (discovery `wmeter_<id>_<key>`), `fota.c`, `health.c`, `smp_hooks.c`, `diag.c`, `clock.c`, `button.c` (short press publishes, 10 s = factory reset): as zephyr-ha-led.
- Planned reboots go through `app_reboot()`: reading stored, MQTT `offline`, log flushed. Never call `sys_reboot` directly for them.

More: `docs/README.md` (index), `docs/architecture/overview.md`, `docs/agents/development.md`. User docs: `README.md`.

## Rules for agents

- Never type, read back or store a real password (Wi-Fi, MQTT, admin). The owner enters them (phone setup page, shell). Test saves with empty password fields.
- Never `esptool erase-flash` a board unless the owner asked: it wipes its configuration and the stored reading.
- Never `meter set` a board at the meter without the owner's reading from the dial: the reading is the product.
- The zled boards (`404cca57c89c`, `404cca57ca3c`) run zephyr-ha-led: check the MAC (`esptool read-mac`) before flashing this firmware.
- A temporary test image with auth bypassed must never be committed.
- Images are signed with MCUboot's public development key (ISSUE-0002): never call a build production-ready.
- Keep `README.md`, `CHANGELOG.md`, `GLOSSARY.md` and `docs/` in step with every user-visible change. The owner's network docs (`~/projects/home-network`: spec 11, `docs/nodes/iot-14.md`, `docs/services/mosquitto.md`) list the firmware version on the board.
