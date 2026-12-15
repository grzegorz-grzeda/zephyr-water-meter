---
id: SPEC-0002
type: spec
title: Production readiness baseline
status: ready
group: security
related: [arch/overview, SPEC-0001, ADR-0001, ADR-0003]
created: 2026-12-15
updated: 2026-12-15
source: carried over from zephyr-ha-led SPEC-0001 (same platform, same gaps)
---

# SPEC-0002: Production readiness baseline

The gaps between this showcase and the owner's IoT defaults (secure boot, signed firmware, per-device identity, secured CI and keys, SBOM, FOTA with rollback). FOTA with rollback, downgrade prevention and the SBOM are done; this spec tracks the rest.

## Problem

Anyone can sign an image (public development key), secrets sit in plain flash, the LAN sees MQTT and the admin password in clear text, SMP accepts uploads from anyone, and nothing is tested automatically.

## Goals / Non-goals

Goals: close each gap in its own release without breaking the SemVer contract where avoidable. Non-goals: certification, a cloud backend.

## Requirements

- Images signed with an own key pair (ECDSA P-256, A/B slots), CI builds dev-signed, the owner signs releases locally (owner's firmware-keys defaults; home-network ADR-0007).
- Every merge builds and runs unit tests (done from v0.1.0).
- MQTT over TLS with a per-device identity; the configuration page over HTTPS or equivalent.
- Secure boot and flash encryption validated on a spare board first (eFuses are one-way).
- No unauthenticated image upload path.

## Rollout

Unit tests in CI are there from v0.1.0. Then ISSUE-0002, ISSUE-0005, ISSUE-0003, ISSUE-0004. Key changes and TLS are MAJOR if existing boards need USB or re-provisioning.

## Acceptance criteria

- [ ] ISSUE-0002 .. ISSUE-0005 done.
- [ ] `docs/architecture/overview.md` security table has no open gap.

## Risks / Open questions

- Key rotation through the spare (B) slot.
- TLS memory cost on the ESP32-C6 next to Wi-Fi and the HTTP server.
