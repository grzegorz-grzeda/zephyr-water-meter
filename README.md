# zephyr-water-meter

Reads a mechanical water meter into Home Assistant without touching it. A QMC5883L
magnetometer on the outside of the meter body sees the magnet that couples the impeller
to the dial turn with the water. The firmware counts those Revolutions and turns them
into a meter reading in m³ and a flow in L/min.

Zephyr on a MuseLab nanoESP32-C6, the same board and platform as
[zephyr-ha-led](https://github.com/grzegorz-grzeda/zephyr-ha-led): Wi-Fi with a setup
access point, a configuration page, MQTT with Home Assistant discovery, MCUboot, FOTA
from Home Assistant or over SMP.

Built for a B Meters GSD8 (single-jet, dry dial, cold water). It should work on any
dry-dial meter with a magnetic coupling; wet-dial meters have no magnet to see.

## Features

- 200 Hz sampling on the sensor's data-ready pin. Counting on the axis that swings
  most, with a self-centring Schmitt trigger, so the sensor's orientation does not
  matter and a moved sensor recentres itself within about 20 s.
- Reading in m³ (µL inside), stored once a minute while water runs and before every
  restart or update. A power cut loses at most the last minute of counting.
- Flow over the last 10 s. Home Assistant gets it every 10 s while water runs and
  every minute otherwise.
- Calibration from the shell: draw a known volume, type how much it was.
- Home Assistant: Water total for the Energy dashboard, Water flow, Water running,
  Set reading, Litres per revolution, Minimum swing, plus diagnostics (Magnet swing,
  Sample rate, Magnetometer problem, Wi-Fi, uptime, last reset) and a firmware update entity.
- Configuration page with an admin password. Read-only HTTP API `GET /api/meter`.
- MCUboot with rollback and downgrade prevention, a task watchdog, SNTP clock.

## Hardware

| Part | Connection |
|---|---|
| MuseLab nanoESP32-C6 | USB-C 5 V from a phone charger |
| GY-271 module with a **QMC5883L** (I2C address 0x0d) | VCC → 3V3, GND → GND, SDA → GPIO6, SCL → GPIO7, DRDY → GPIO18 |

Many GY-271 modules carry an HMC5883L (address 0x1e) instead. The log says
`chip ID ... not a QMC5883L` then; this firmware reads only the QMC5883L.

Keep the wires to the sensor short (under 30 cm) and the board away from the meter.
Fix the sensor to the meter body with tape or a clip. Where exactly is found with
`meter raw` (below).

## Build and flash

The repo is a west manifest (`west.yml`) pinning the Zephyr commit it is tested against.
Fresh workspace (Zephyr SDK with the `riscv64-zephyr-elf` toolchain):

```sh
mkdir wmeter-ws && cd wmeter-ws
git clone https://github.com/grzegorz-grzeda/zephyr-water-meter
west init -l zephyr-water-meter && west update && west blobs fetch hal_espressif
west build -p -b esp32c6_devkitc/esp32c6/hpcore --sysbuild zephyr-water-meter -d build
west flash -d build --esp-device /dev/ttyACM0
```

Unit tests of the pure logic (counting, volume math, form checks, FOTA header, time
zones) run on the host:

```sh
west twister -T zephyr-water-meter/tests -p native_sim/native/64
```

Releases (CI): a `vX.Y.Z` tag that matches `VERSION` builds, makes an SPDX SBOM and
publishes `zephyr-water-meter-v*.signed.bin` (FOTA), `mcuboot-v*.bin` (USB at 0x0), the
SBOM and `SHA256SUMS`. Images are signed with MCUboot's development key: not for production.

The UART console is on the board's USB port, 115200 baud.

## Setup

With no Wi-Fi network stored (first boot, factory reset) the device opens an **open**
access point `wmeter-<last 6 of the device ID>`:

1. Join it; the phone shows the configuration page. If not, open `http://192.168.4.1/`.
2. Fill in your Wi-Fi network, the MQTT broker and an **admin password** (at least 8
   characters), then **Save and restart**.
3. The device joins your network. Without a saved configuration it reboots after 15 min
   and opens the access point again.

Anyone nearby can configure the device while the access point is up: set it up right away.

On your network the page is at `http://wmeter-<mac>.local/`, user `admin`. Tabs: Status
(reading, flow, sensor, swing, network), Wi-Fi, MQTT, Meter, Time, Firmware, Access.
Passwords are never shown; an empty password field keeps the stored one. Saving checks
every value, stores and restarts. The page is plain HTTP on your LAN.

## Placing the sensor and calibrating

1. Open a tap. In the shell, `meter raw 30` prints the three axes, their swing and the
   Revolutions ten times a second. Move the sensor around the meter body until one axis
   swings clearly (a few hundred counts or more; 120 counts = 1 µT).
2. Close the tap and watch the swing fall back to noise. Set the minimum between the two,
   e.g. `meter minamp 300`. Nothing below it counts.
3. At full flow, `revs` must not go up by more than a quarter of the sample rate (50
   per second at 200 Hz), and `meter` must show `"skipped":0`.
4. `meter cal start`, fill a bucket with a known volume (10 L), `meter cal end 10`. The
   firmware stores litres per Revolution. Repeat at a slow and a full flow; the results
   should agree within 2 %.
5. `meter set 305.6952` with the reading from the dial. Home Assistant (Set reading) and
   the page (Meter tab) do the same.
6. In Home Assistant: Settings → Dashboards → Energy → Water consumption → Water total.

Check the dial against Home Assistant after a week. If they drift apart, adjust Litres
per revolution by the same ratio.

## Shell

| Command | Does |
|---|---|
| `meter` | Meter and settings as JSON (as published) |
| `meter set <m³>` | Set the reading, stored at once |
| `meter lpr <litres>` | Litres per Revolution |
| `meter minamp <counts>` | Minimum swing that counts |
| `meter cal start` / `meter cal end <litres>` | Calibration |
| `meter raw [s]` | Raw axes, swing and Revolutions, 10 lines a second |
| `diag` | Link and health JSON; `diag hang` tests the watchdog |
| `clock`, `clock tz <TZ>`, `clock server <host>` | Wall clock |
| `web pass <password>`, `web token [new\|off]`, `web setup` | Page, API token, setup AP |
| `fota url <url>`, `fota [url]` | HTTP FOTA |
| `wifi cred ...`, `settings ...` | Zephyr's own |

## MQTT topics

Prefix `wmeter` (`app/prefix`), then the device ID.

| Topic | Payload |
|---|---|
| `wmeter/<id>/status` | `online` / `offline` (retained, last will) |
| `wmeter/<id>/meter` | `{"total":305.695200,"flow":6.20,"flowing":true,"revs":1234,"amp":850,"axis":"x","sensor":true,"rate":200,"skipped":0}` (retained): m³, L/min |
| `wmeter/<id>/settings` | `{"lpr":0.100000,"min_amp":300}` (retained) |
| `wmeter/<id>/total/set` | new reading in m³, e.g. `305.6952` |
| `wmeter/<id>/lpr/set` | litres per Revolution |
| `wmeter/<id>/min_amp/set` | minimum swing, counts |
| `wmeter/<id>/diag` | `{"rssi":..,"ssid":..,"ip":..,"uptime":..,"reset":..,"time":..,"synced":..}` |
| `wmeter/<id>/version`, `wmeter/<id>/update/install`, `wmeter/latest` | firmware update entity |
| `wmeter/<id>/restart` | `PRESS` restarts |

Discovery under `homeassistant/<component>/wmeter_<id>_<key>/config` (retained). For a
Mosquitto ACL: `wmeter/#` and each discovery topic listed one by one, since `+` cannot
match part of a level.

## HTTP API

Make a token on the Access tab (shown once) or with `web token new`, then:

```sh
curl -H 'Authorization: Bearer <token>' http://wmeter-<mac>.local/api/meter
```

It answers the `meter` JSON above. Read only: setting the reading goes through MQTT, the
page or the shell.

## Update from Home Assistant

As in zephyr-ha-led (ADR-0002): **Install** on the Firmware entity makes the device
download `app/fw_url` over plain HTTP from Home Assistant's `/local/`, write it to slot 1
and reboot into it. The default is
`http://homeassistant.local:8123/local/wmeter/zephyr-water-meter.signed.bin`. A release
check automation fetches the release asset
`zephyr-water-meter-v<version>.signed.bin` into `/config/www/wmeter/` with the
Downloader integration, then publishes the version to `wmeter/latest` (retained). The
zephyr-ha-led README has the full automation; change `zled` to `wmeter` and the repo name.

The reading is stored before the update reboots, so nothing is lost. The new image is
confirmed after its first MQTT connection; otherwise MCUboot goes back to the old one
after 5 minutes.

## FOTA and settings over SMP

```sh
IMG=build/zephyr-water-meter/zephyr/zephyr.signed.bin
smpmgr --ip wmeter-<id>.local --timeout 15 --mtu 512 image upload $IMG
smpmgr --ip wmeter-<id>.local image state-read          # slot 1 hash
smpmgr --ip wmeter-<id>.local image state-write <hash>  # test boot
smpmgr --ip wmeter-<id>.local os reset
```

Settings over SMP are write only, and only keys without secrets: `host`, `port`, `user`,
`prefix`, `discovery`, `lpr` (µL), `min_amp`, `fw_url`, `ntp`, `tz`. They apply after a
restart (`scripts/smp_setting.py <ip> min_amp 300 --reset`). SMP has no authentication
(ISSUE-0005).

## BOOT button

| Press | Action |
|---|---|
| short (< 1 s) | publish the meter now |
| hold 10 s | factory reset: Wi-Fi, MQTT, admin password, settings **and the reading** erased; setup mode |

## License

Apache-2.0
