# ZuriGen MedAssist — Configuration Directory

> ⚠️ **All data in this directory is entirely synthetic. No patient, clinical, or facility information is included.**

---

## Directory Structure

```
config/
├── schemas/                  # JSON Schema (draft-07) validators
│   ├── policy-config.schema.json
│   ├── map.schema.json
│   └── scenario.schema.json
├── maps/                     # Hospital map definitions
│   └── hospital-demo.json
├── policies/                 # Robot supervision policy configurations
│   └── hospital-demo-policy.json
├── scenarios/                # Individual scenario definition files
│   ├── clear-corridor.json
│   ├── person-in-path.json
│   ├── restricted-zone.json
│   ├── stale-perception.json
│   └── emergency-latched.json
├── scenarios.json            # Scenario registry (all scenarios + expected verdicts)
└── README.md                 # This file
```

---

## Purpose of Each Directory

### `schemas/`
JSON Schema (draft-07) files that define the shape and constraints for each class of configuration file. These schemas are authoritative — any config file that fails validation must not be loaded at runtime.

| Schema file | Validates |
|---|---|
| `policy-config.schema.json` | Policy config files in `policies/` |
| `map.schema.json` | Map definition files in `maps/` |
| `scenario.schema.json` | The top-level `scenarios.json` registry |

### `maps/`
Hospital map definitions. Each map defines:
- **bounds** — the axis-aligned bounding box of the navigable space in metres
- **locations** — named point waypoints (dispatch, delivery stations, corridor midpoints, clinical areas)
- **zones** — polygon regions with access-control classifications (`PUBLIC`, `RESTRICTED`, `TEMPORARY_CLOSURE`)

Coordinates use metres with the origin at the hospital entrance (south-west corner of the map).

### `policies/`
Robot supervision policy configurations. Each policy defines the safety rules applied by the `PolicyEngine` during motion proposal evaluation:
- Observation freshness threshold (`max_observation_age_ms`)
- Minimum sensor confidence (`minimum_observation_confidence`)
- Maximum permitted speed (`max_linear_speed_mps`)
- Protective envelope radius (`protective_radius_m`)
- Zone access authorization per mission type
- Evaluation rule order (`evaluation_order`)

### `scenarios/`
Individual scenario definition files. Each scenario captures the full robot, mission, proposal, and sensor state used as input to a single policy evaluation run. Scenarios are the primary mechanism for deterministic regression testing of the `PolicyEngine`.

### `scenarios.json`
The top-level scenario registry. Lists every scenario ID and its `expected_verdict`. Used by the test harness to discover and batch-run all scenarios. The `scenario_files` array lists the relative paths to individual scenario files for tooling that needs them.

---

## How Schemas Are Used

1. **At load time** — the `ConfigLoader` validates each JSON file against its schema before returning it to callers. A validation failure is a fatal error.
2. **In CI** — the schema validation test suite (`tests/schema_validation/`) runs `ajv` (or equivalent) against every file in `maps/`, `policies/`, and `scenarios/` as part of the standard build.
3. **During authoring** — schema files can be referenced directly in editors (VS Code, etc.) by adding a `"$schema"` key to the config file pointing to the local path, enabling inline validation.

---

## Policy Hash Computation

The `PolicyEngine` computes a SHA-256 hash of the loaded policy at startup and records it in every audit log entry. This provides tamper evidence for the active policy.

**Method:**
1. Load the policy JSON file verbatim (no normalisation).
2. Canonicalize: parse into a JSON value and re-serialize with keys sorted lexicographically and no insignificant whitespace (RFC 8785 JSON Canonicalization Scheme, or equivalent deterministic serialization).
3. Compute `SHA-256` over the UTF-8 bytes of the canonical form.
4. Encode as lowercase hex string.

The resulting hash is logged as `policy_hash` in every `MotionAuthorizationResponse` and audit event.

---

## Safety Notice

> **All map coordinates, zone definitions, location names, policy parameters, and scenario data in this directory are entirely synthetic and fabricated for demonstration purposes only.**
>
> No real hospital layout, patient data, clinical workflow, or operational configuration is represented. This configuration must not be used to supervise real robotic systems without independent safety review and validation.
>
> The `"simulation_only": true` field in every policy file is a mandatory safety interlock. Any policy file without this field, or with this field set to `false`, will be rejected by the `PolicyEngine` loader.
