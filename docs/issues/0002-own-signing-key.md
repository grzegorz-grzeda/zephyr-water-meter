---
id: ISSUE-0002
type: issue
title: Own signing keys instead of MCUboot's development key
status: ready
spec: SPEC-0002
group: security
related: [ADR-0001, ADR-0002]
created: 2026-12-15
updated: 2026-12-15
---

# ISSUE-0002: Own signing keys instead of MCUboot's development key

Per the owner's firmware-keys defaults (home-network ADR-0007): one ECDSA P-256 key pair per product with a spare (A/B) slot, `zephyr-water-meter-fw-signing-a` / `-b`, held in the password manager with a paper backup. CI builds dev-signed; the owner signs releases locally.

## Acceptance criteria

- [ ] MCUboot built with the public halves of A and B; flashed over USB once (MAJOR: needs USB).
- [ ] A release image signed with A boots; one signed with the development key is rejected.
- [ ] Release procedure in `docs/agents/development.md` says how to sign locally.
