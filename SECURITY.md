# Security policy

## Supported versions

Only the latest release (see [VERSION](VERSION) and GitHub Releases) gets fixes. Update
through Home Assistant (firmware update entity) or `west flash`.

## Reporting a vulnerability

Report privately through GitHub: **Security → Report a vulnerability** on this repository
(private advisory). Do not open a public issue. Expect an acknowledgement within 7 days.

Include: firmware version, board, steps to reproduce, impact.

## Status

The firmware is used privately and is not placed on the EU market. Before it is, the
Cyber Resilience Act duties (vulnerability handling, reporting, SBOM, secure updates) apply;
the gap list is [SPEC-0002](docs/specs/0002-production-readiness-baseline.md). Known gaps
today: MCUboot development signing key, plaintext MQTT and HTTP, no secure boot or flash
encryption.
