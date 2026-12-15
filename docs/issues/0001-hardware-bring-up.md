---
id: ISSUE-0001
type: issue
title: Bring-up at the meter, calibration, Energy dashboard
status: ready
spec: SPEC-0001
group: firmware
related: [agent/development]
created: 2026-12-15
updated: 2026-12-15
---

# ISSUE-0001: Bring-up at the meter, calibration, Energy dashboard

First board at the real meter (home-network `iot-14`, tickets 39-41).

## Steps

1. Wire the GY-271 to a new nanoESP32-C6: VCC 3V3, GND, SDA GPIO6, SCL GPIO7, DRDY GPIO18. Flash over USB; the log shows `QMC5883L found`, `meter` shows `"rate":200`.
2. Provision (setup AP), MQTT user from the owner.
3. At the meter: `meter raw 30` with a tap open, move the sensor until one axis swings most; note the swing with water and the noise without. Set `meter minamp` between them.
4. Full flow: `meter raw` shows at least 4 samples per Revolution (`revs` steps no faster than rate/4), `"skipped":0`.
5. `meter cal start`, draw 10 L into a bucket, `meter cal end 10`. Repeat at slow and full flow; within ±2 %.
6. `meter set <dial reading>`; add Water total to HA Energy → Water.

## Acceptance criteria

- [ ] Zero counts over 10 min without water.
- [ ] Bucket tests within ±2 %.
- [ ] HA total vs dial within 0.01 m³ after a week.
- [ ] Restart (HA button), FOTA (HA Install) and a power cut keep the reading.
