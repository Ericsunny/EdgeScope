# Versioning and schema compatibility

EdgeScope has two independent version axes. Keeping them separate is
deliberate: the wire format should change far less often than the product.

## Product version

- The single source of truth is the `VERSION` file in the repository root.
- Release tags are `v<VERSION>` (for example `v0.1.0`). The release workflow
  fails if the tag and `VERSION` disagree.
- Before 1.0.0, minor releases may contain breaking changes. Every breaking
  change is called out in `CHANGELOG.md`.

## Data schemas

Collectors and tools emit versioned NDJSON schemas, including
`edgescope/1` (samples), `edgescope/switch/1`, `edgescope/pmu/1`,
`edgescope/trace-end/1`, `edgescope-timing/1`, `edgescope-tcp/1`,
`edgescope/report/1`, and `edgescope/incident/1`.

Compatibility rules:

- Within a schema major version, fields may be **added**; existing fields are
  not removed, renamed, or given a different meaning or unit.
- A metric that cannot be read reliably is emitted as `null`. Consumers must
  treat `null` as "unknown", never as zero.
- Removing or redefining a field requires a new schema major version
  (for example `edgescope/2`), and the changelog must describe the migration.
- The gateway validates the schema identifier of every stream and rejects a
  stream whose schema it does not understand, rather than rendering partial
  or misinterpreted data. When upgrading, upgrade the workstation gateway and
  the target collector from the same release to avoid a mismatch.

## Supported platforms

| Component | Platform | Status |
|---|---|---|
| Collector (`edgescope`, `-trace`, `-timing`) | linux-arm64 (RK3568) | Verified on hardware |
| Collector | linux-x86_64 | Verified in CI and locally |
| Collector | RK3588 / other SoCs | Not claimed; reports welcome |
| Gateway (`web/server.mjs`) | Node.js >= 22, any OS | Built-in modules only, no dependencies |

`edgescope-trace` requires perf access; `edgescope-timing` requires tracefs
access and target symbols. Missing permissions produce explicit errors.
