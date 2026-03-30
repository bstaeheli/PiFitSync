---
ID: 3
Origin: 3
UUID: 9e70e6e8
Status: Committed

# Approval Tracking
User_Approved: true
User_Approved_Date: 2026-03-27
Critic_Approved: true
Critic_Approved_Date: 2026-03-27
UAT_Approved: true
UAT_Approved_Date: 2026-03-28
DevOps_Committed: true
DevOps_Committed_Date: 2026-03-30
---

# Plan 003 — Endurain Monitor and Sleep Upload

**Epic Alignment**: Roadmap Epic 1.4 — Monitor and Sleep FIT Upload to Endurain
**Delivery Milestone**: Release v1.0

## Change Log

| Date       | Agent   | Change                  | Rationale |
|------------|---------|-------------------------|-----------|
| 2026-03-27 | Planner | Initial plan created    | Deliver roadmap Epic 1.4 on top of the approved Activity upload path |
| 2026-03-27 | Planner | Addressed Critic feedback | Explicitly define the production sync-path expansion and require architecture documentation update |
| 2026-03-27 | Implementer | Implementation started | All 6 tasks in Phase 1 (GOAL-001) |
| 2026-03-28 | UAT | UAT Complete | All acceptance criteria met; APPROVED FOR RELEASE |
| 2026-03-30 | DevOps | Stage 1 committed locally | Closed plan artifacts, recorded deployment readiness, and finalized the local commit chain |

## 1. Value Statement and Business Objective

> As an athlete, I want my daily health data from `GARMIN/Monitor` to be uploaded to Endurain automatically, so that my complete health picture is available in my own infrastructure alongside my training activities.

## 2. Objective

Extend the existing Endurain integration in `fit-sync-usb` so that the standard USB/MTP production sync path expands from Activity-only to Activity+Monitoring, and files currently classified by PiFitSync as `Monitoring` are uploaded through the same authenticated Endurain upload path that is already used for Activity FIT files.

Success means:
- the default production USB/MTP sync path now copies both Activity and `Monitoring` FIT files
- existing Activity upload behaviour remains unchanged
- newly-copied `Monitoring` FIT files are uploaded once through the existing Endurain endpoint and deduplicated through the shared SQLite upload-state DB

## 3. Requirements & Constraints

### Requirements

- REQ-001: The system MUST upload newly-copied FIT files that PiFitSync currently classifies as `Monitoring` to Endurain using the existing authenticated upload path.
- REQ-001A: The standard USB/MTP production sync path MUST expand from Activity-only to Activity+Monitoring so that `Monitoring` FIT files participate in normal service-driven sync runs without requiring `-a`.
- REQ-002: The system MUST reuse the existing Endurain configuration file, authentication flow, TLS behaviour, and shared SQLite upload-state DB introduced for Activity upload.
- REQ-003: The system MUST NOT re-upload successfully uploaded `Monitoring` FIT files; deduplication MUST use the same DB and identity scheme as Activity upload.
- REQ-004: Failures in `Monitoring` upload MUST be logged and MUST NOT block local FIT copy, Activity upload, or continued processing of later files in the same run.
- REQ-005: When Endurain integration is disabled, absent, or invalid, `Monitoring` upload MUST be a no-op while the expanded Activity+Monitoring local-copy behaviour remains available in the standard sync path.
- REQ-006: This plan MUST cover the full existing `Monitoring` classification used by PiFitSync today, not only an inferred subset of explicit sleep files.
- REQ-007: Existing Activity upload behaviour from Plan 002 MUST remain unchanged.

### Security Requirements

- SEC-001: The plan MUST reuse the existing credential-handling posture: no credentials or Bearer tokens may be written to disk or logged.
- SEC-002: The existing config-file validation rules remain mandatory for `Monitoring` upload as well: regular file only, owned by the effective user, not readable by group or other.
- SEC-003: Uploading additional file categories MUST NOT introduce new config keys, alternate auth flows, or weaker transport defaults.

### Constraints

- CON-001: Implementation MUST stay inside the existing C++ `fit-sync-usb` + `Endurain` integration path; no new helper binary or service is introduced.
- CON-002: The Endurain endpoint remains `POST /api/v1/activities/create/upload`; no new external contract is introduced.
- CON-003: File-type scope is defined by PiFitSync's existing `Monitoring` classification in storage/file-type handling, including `FST_MONITORING_A`, `FST_MONITORING_DAILY`, and `FST_MONITORING_B`.
- CON-004: The existing CLI and service wiring MUST remain compatible.
- CON-005: Performance optimisation is not a special goal for this plan; prefer clarity, reuse, and correctness.
- CON-006: The accepted backwards-compatibility change for this epic is that normal USB/MTP sync runs now copy Activity+Monitoring instead of Activity-only.

### Guidelines

- GUD-001: Prefer extending the existing upload orchestration rather than adding a parallel second code path for `Monitoring` files.
- GUD-002: Reuse existing logging, dedup, and upload abstractions so that Activity and `Monitoring` uploads fail consistently and remain easy to reason about.

## 4. Contracts

None — this plan reuses the existing Endurain config file, auth endpoint, upload endpoint, and upload-state DB contracts from Plan 002 without introducing a new public boundary. The runtime behavior change is internal to the existing sync pipeline.

## 5. Backwards Compatibility

- BACKCOMPAT-001: The `fit-sync-usb` CLI interface remains unchanged and compatible.
- BACKCOMPAT-002: Existing Activity upload behaviour remains unchanged.
- BACKCOMPAT-003: This epic intentionally changes the default USB/MTP local-copy scope from Activity-only to Activity+Monitoring in normal production runs.
- BACKCOMPAT-004: `Monitoring` upload is additive only; local copy remains the source of truth.
- BACKCOMPAT-005: When Endurain config is absent, disabled, or invalid, uploads are skipped, but the accepted Activity+Monitoring local-copy scope remains in effect.

## 6. Testing Scope

- TEST-SCOPE-001: Unit tests are REQUIRED for any new file-type classification, upload-routing, or dedup helper logic added for `Monitoring` uploads.
- TEST-SCOPE-002: Integration testing is REQUIRED against a real Endurain instance or equivalent HTTP stub to confirm that `Monitoring` FIT files are accepted by the same upload endpoint.
- TEST-SCOPE-003: Manual regression verification is REQUIRED to confirm Activity upload behaviour remains unchanged.
- TEST-SCOPE-004: Manual regression verification is REQUIRED to confirm the default production sync path now copies Activity+Monitoring files in a normal service-driven run.
- TEST-SCOPE-005: Manual regression verification is REQUIRED to confirm that disabling or misconfiguring Endurain suppresses uploads only, not the new Activity+Monitoring local-copy scope.

## 7. Implementation Plan

### Phase 1: Extend the Existing Endurain Upload Path to Monitoring Files

**GOAL-001**: The default production sync path copies Activity+Monitoring files, and `fit-sync-usb` uploads newly-copied `Monitoring` FIT files through the existing Endurain path, once per file, without regressing Activity upload behaviour.

| ID       | Task | Depends On | Status |
|----------|------|------------|--------|
| TASK-001 | Change the standard production sync-path selection so normal USB/MTP runs include both Activity and existing `Monitoring` classifications without requiring `-a` | — | not-started |
| TASK-002 | Centralise the in-scope Endurain upload decision so both Activity and `Monitoring` classifications are handled explicitly in one place | TASK-001 | not-started |
| TASK-003 | Extend the upload flow in `fit-sync-usb` so newly-copied `Monitoring` FIT files are routed through the existing Endurain upload path after successful local write | TASK-001, TASK-002 | not-started |
| TASK-004 | Reuse the shared SQLite upload-state DB and confirm the existing dedup identity covers `Monitoring` files without changing Activity semantics | TASK-002 | not-started |
| TASK-005 | Add or update unit and regression tests for the expanded copy scope, upload-routing, and dedup behaviour | TASK-001, TASK-004 | not-started |
| TASK-006 | Update user and architecture documentation to state that normal sync now covers Activity+Monitoring and that `Monitoring` files use the same optional Endurain upload path | TASK-003 | not-started |

### USER-TASK Items

| ID            | Task | Justification | Critic Approved |
|---------------|------|---------------|----------------|
| USER-TASK-001 | Validate on the target Linux/device environment that at least one real `GARMIN/Monitor` FIT file uploads successfully to Endurain | Requires physical device data and target environment connectivity | Pending |

## 8. Alternatives

- ALT-001: Add a second, dedicated `Monitoring` upload client or endpoint branch — Rejected: duplicate logic without benefit because the roadmap and architecture already confirm the same endpoint accepts these FIT files.
- ALT-002: Introduce a separate dedup DB/table for `Monitoring` uploads — Rejected: unnecessary complexity because the user approved reuse of the shared DB and identity scheme.

## 9. Dependencies

- DEP-001: Existing Plan 002 Endurain integration in `fit-sync-usb`
- DEP-002: Endurain upload endpoint `POST /api/v1/activities/create/upload`
- DEP-003: Existing shared SQLite DB at `~/FitSyncData/endurain-upload-state.db`
- DEP-004: Existing config contract at `~/.config/fit-sync/endurain.conf`
- DEP-005: Existing USB/MTP service-driven runtime path that currently invokes `fit-sync-usb` in Activity-only mode

## 10. Files

- FILE-001: `src/fit-sync-usb.cpp` (MODIFY)
- FILE-002: `src/Endurain.h` (MODIFY if needed)
- FILE-003: `src/Endurain.cpp` (MODIFY if needed)
- FILE-004: `src/EndurainTests.cpp` (MODIFY)
- FILE-005: `readme.md` (MODIFY)
- FILE-006: `architecture.md` (MODIFY)

## 11. Tests

- TEST-001: Unit test that the default sync-path selection includes existing `Monitoring` classifications while preserving Activity handling
- TEST-002: Unit test that the upload-routing logic includes existing `Monitoring` classifications and preserves Activity handling
- TEST-003: Unit test that dedup checks for `Monitoring` files use the shared upload-state DB without altering Activity outcomes
- TEST-004: Integration run with Endurain enabled: a normal service-equivalent sync run copies and uploads a newly-seen `Monitoring` FIT file
- TEST-005: Integration run with Endurain enabled: a second run does not re-upload the same `Monitoring` FIT file
- TEST-006: Regression run: Activity upload behaviour remains unchanged
- TEST-007: Regression run: Endurain disabled/misconfigured still results in Activity+Monitoring local copy without uploads
- TEST-008: Documentation regression check: architecture and README both describe the new Activity+Monitoring default scope

## 12. Risks

- RISK-001: Existing upload logic may be too Activity-specific, leading to duplicated branching when adding `Monitoring` support. Mitigation: TASK-002, GUD-001.
- RISK-002: The current dedup identity might collide unexpectedly across Activity and `Monitoring` files with similar metadata. Mitigation: TASK-004, TEST-003.
- RISK-003: Real-world `Monitoring` FIT files may expose endpoint acceptance differences not seen in the roadmap review. Mitigation: TEST-004, USER-TASK-001.
- RISK-004: Extending the upload trigger could unintentionally affect Activity behaviour. Mitigation: REQ-007, TEST-006.
- RISK-005: Expanding the default copy scope changes shipped runtime behaviour and could increase copied volume or expose latent handling gaps for `Monitoring` files. Mitigation: REQ-001A, TEST-001, TEST-004, TEST-007.

### Failure Modes (FM-*)

- FM-001: `Monitoring` files are never selected in normal production runs because the default sync path remains Activity-only. Impact: business value not delivered. Mitigated by: TASK-001, TEST-001, TEST-004.
- FM-002: `Monitoring` upload failures disable or interfere with Activity upload in the same run. Impact: regression in existing delivered capability. Mitigated by: REQ-004, TEST-006.
- FM-003: Shared dedup state causes false positives or false negatives for `Monitoring` files. Impact: missed uploads or duplicate uploads. Mitigated by: TASK-004, TEST-003, TEST-005.
- FM-004: Endpoint behaviour differs for `Monitoring` FIT files on a real Endurain instance. Impact: runtime upload failure despite code success. Mitigated by: TEST-004, USER-TASK-001.
- FM-005: Architecture and user docs continue to describe Activity-only behaviour after implementation. Impact: documentation drift and future planning errors. Mitigated by: TASK-006, TEST-008.

## 13. Assumptions

- ASSUMPTION-001: Endurain continues to accept raw `Monitoring` FIT files through the same upload endpoint confirmed in the roadmap.
- ASSUMPTION-002: PiFitSync's current `Monitoring` classification is the intended scope boundary for this epic.
- ASSUMPTION-003: The existing shared dedup identity is sufficient unless implementation evidence shows a concrete collision risk.
- ASSUMPTION-004: No special SLA or throughput target is required beyond preserving current sync stability.
- ASSUMPTION-005: The user-approved behaviour change from Activity-only to Activity+Monitoring in the normal production sync path is acceptable for the current deployment.

## 14. Open Questions

- OPENQ-001 [RESOLVED]: Shared SQLite upload-state DB and identity scheme should be reused.
- OPENQ-002 [RESOLVED]: Scope includes everything PiFitSync currently classifies as `Monitoring`.
- OPENQ-003 [RESOLVED]: No special performance or SLA constraints.
- OPENQ-004 [RESOLVED]: This is an additive extension; local copy and Activity upload must continue unchanged when `Monitoring` upload fails.
- OPENQ-005 [RESOLVED]: The normal production sync path should expand from Activity-only to Activity+Monitoring.
- OPENQ-006 [RESOLVED]: The resulting change in local-copy behaviour is accepted as part of Epic 1.4.
- OPENQ-007 [RESOLVED]: `architecture.md` must be updated as a mandatory deliverable.

## 15. Approval & Sign-off

| Role    | Agent/Person | Approved | Date |
|---------|--------------|----------|------|
| Planner | Planner      | Yes      | 2026-03-27 |
| Critic  | Critic       | No       | — |
| User    | User         | No       | — |

## 16. Traceability Map

| Requirement | Tasks | Tests | Risk | Failure Mode |
|-------------|-------|-------|------|--------------|
| REQ-001 | TASK-002, TASK-003 | TEST-002, TEST-004 | RISK-001, RISK-003 | FM-001, FM-004 |
| REQ-001A | TASK-001 | TEST-001, TEST-004, TEST-007 | RISK-005 | FM-001 |
| REQ-002 | TASK-003, TASK-004 | TEST-003, TEST-004 | RISK-001, RISK-003 | FM-003, FM-004 |
| REQ-003 | TASK-004 | TEST-003, TEST-005 | RISK-002 | FM-003 |
| REQ-004 | TASK-003 | TEST-006 | RISK-004 | FM-002 |
| REQ-005 | TASK-001, TASK-003, TASK-006 | TEST-007, TEST-008 | RISK-004, RISK-005 | FM-002, FM-005 |
| REQ-006 | TASK-001, TASK-002, TASK-003 | TEST-001, TEST-002, TEST-004 | RISK-001, RISK-003 | FM-001, FM-004 |
| REQ-007 | TASK-002, TASK-003, TASK-004 | TEST-002, TEST-006 | RISK-004 | FM-002 |