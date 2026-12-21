---
id: ISSUE-0002
type: issue
title: Own signing key instead of MCUboot's development key
status: ready
spec: SPEC-0002
group: security
related: [ADR-0001, ADR-0002]
created: 2026-12-15
updated: 2026-12-21
---

# ISSUE-0002: Own signing key instead of MCUboot's development key

Per home-network ADR-0009 (owner, 2026-12-21, replacing ADR-0007 for home firmware): one ECDSA P-256 key, `home-fw-signing-a`, shared by every home firmware that boots through MCUboot (zled, intercom, the Jimny thermometer and this meter). It lives only in the Password vault (KeePassXC), with no passphrase, no paper backup and no spare B key. CI builds dev-signed; the owner signs releases locally. Sysbuild MCUboot accepts a comma-separated `SB_CONFIG_BOOT_SIGNATURE_KEY_FILE`, so a spare key can be appended later without a fork.

## Acceptance criteria

- [ ] MCUboot built with the public key of `home-fw-signing-a` only; flashed over USB once (MAJOR: needs USB).
- [ ] A release image signed with `home-fw-signing-a` boots; one signed with the development key is rejected.
- [ ] Release procedure in `docs/agents/development.md` says how to sign locally.
