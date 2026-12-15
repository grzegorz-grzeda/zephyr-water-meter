# Changelog

All notable changes follow [Keep a Changelog](https://keepachangelog.com/) and
[SemVer](https://semver.org/).

## [Unreleased]

### Added

- Water meter reader for the nanoESP32-C6 with a QMC5883L magnetometer (I2C0: SDA GPIO6,
  SCL GPIO7; DRDY GPIO18), 200 Hz: Revolutions of the meter's coupling magnet counted
  on the axis with the largest swing, litres per Revolution, the reading in m³ kept in
  settings (saved once a minute and before restarts), flow over the last 10 s.
- Home Assistant over MQTT discovery: Water total (Energy dashboard), Water flow, Water
  running, Set reading, Litres per revolution, Minimum swing, Magnet swing, Sample rate,
  Magnetometer problem, firmware update, restart, Wi-Fi diagnostics.
- Shell `meter`: status, `set`, `lpr`, `minamp`, `cal start` / `cal end <litres>`, `raw`.
- Configuration page with a Meter tab, `GET /api/meter` with a bearer token.
- Platform from zephyr-ha-led v0.20.1: setup AP `wmeter-<id>`, page with admin password,
  MQTT with LWT, MCUboot swap using offset with downgrade prevention, SMP over UDP, HTTP
  FOTA from Home Assistant, task watchdog, SNTP clock.
- Unit tests (counting, volume math, form, FOTA header, time zones) on native_sim in CI.
