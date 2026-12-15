---
id: ADR-0001
type: adr
title: MCUboot with swap using offset and downgrade prevention
status: done
group: firmware
related: [arch/overview]
created: 2026-12-08
updated: 2026-12-08
source: inherited from zephyr-ha-led (decided in development (v0.1.0, v0.9.0))
---

# ADR-0001: MCUboot with swap using offset and downgrade prevention

## Context

The device updates itself over the network and must survive a bad image. The ESP32-C6 has no external RAM for a full image and the flash has room for two 1.75 MB slots.

## Decision

MCUboot via sysbuild, swap using offset (no scratch partition), signature check, and `CONFIG_MCUBOOT_DOWNGRADE_PREVENTION` (an image older than the running one is erased from slot 1; equal versions pass, so a re-install and a revert after a failed test still work). The app also refuses older images before downloading (`fota.c`). Images are signed with MCUboot's public development key until ISSUE-0001.

## Consequences

- The bootloader itself only changes over USB; a board needs `mcuboot-v*.bin` at offset 0 once to get a new bootloader feature.
- A swap takes about 25 s before the app starts: it looks like missing uptime, not a reboot.
- Changing the mode or the partition table is a MAJOR release (USB re-flash, settings layout).
