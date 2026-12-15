---
id: ISSUE-0005
type: issue
title: No unauthenticated image upload over SMP
status: ready
spec: SPEC-0002
group: security
related: [ADR-0002]
created: 2026-12-15
updated: 2026-12-15
---

# ISSUE-0005: No unauthenticated image upload over SMP

SMP over UDP accepts image uploads and resets from anyone on the LAN. Decide between removing it (HTTP FOTA covers updates) or guarding it.

## Acceptance criteria

- [ ] Either SMP is off by default (enable from the shell for a session), or it needs a credential.
- [ ] README and development guide updated; HA Install unaffected.

## Test plan

`smpmgr` from the LAN: refused unless enabled.

## Notes for the agent

`CONFIG_MCUMGR_TRANSPORT_UDP`; the README's "FOTA from a PC" section.

## Out of scope

BLE transport.
