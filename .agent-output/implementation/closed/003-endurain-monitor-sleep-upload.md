---
ID: 3
Origin: 3
UUID: 9e70e6e8
Status: Active
---

# Implementation Record — Plan 003: Endurain Monitor and Sleep Upload

## Plan Reference

`.agent-output/planning/003-endurain-monitor-sleep-upload.md`

## Date

2026-03-30

## Changelog

| Date | Handoff | Request | Summary |
|------|---------|---------|---------|
| 2026-03-27 | Planner -> Implementer | Implement TASK-001 through TASK-006 | All 6 tasks completed, build passes, tests pass |
| 2026-03-30 | User -> Implementer | Close remaining QA gap for TASK-005 | Added a production-faithful USB workflow seam and 5 new automated tests covering default selection, upload routing, disabled Endurain copy behavior, Activity regression, and failure-path disabling |
| 2026-03-30 | Planner | Address post-review follow-up | Fixed `BaseName()` bare-filename behavior, made `make test` execute the suite, and added 3 more workflow/failure-path regressions |

## Implementation Summary

Extended the default USB/MTP production sync path from Activity-only to Activity+Monitoring, and routed newly copied Monitoring FIT files through the existing Endurain upload path with shared dedup. This delivers the Epic 1.4 value statement: automated health data upload alongside training activities.

Three inline helper functions were added to `Storage.h` to centralize file-type classification:
- `IsMonitoringFileType()` — identifies FST_MONITORING_A, FST_MONITORING_DAILY, FST_MONITORING_B
- `IsEndurainUploadEligible()` — returns true for Activity and Monitoring types
- `FileTypeName()` — returns human-readable type name for log messages

The sync-path guard in `ProcessFitFile()` and the upload trigger were updated to use these helpers. The upload method was renamed from `UploadActivityAfterCopy` to `UploadAfterCopy` with type-aware log messages.

On 2026-03-30, TASK-005 was extended with a small shared seam in `UsbSyncWorkflow.{h,cpp}` so the post-parse production workflow can be exercised directly in tests. `ProcessFitFile()` now delegates copy and upload orchestration to `ProcessParsedFitFile()`, and the Endurain upload state machine is exercised through `EndurainUploadWorkflow` with injected callbacks instead of a live HTTP service.

## Milestones Completed

- [x] TASK-001: Default sync-path expanded to Activity+Monitoring
- [x] TASK-002: Endurain upload eligibility centralized via `IsEndurainUploadEligible()`
- [x] TASK-003: Monitoring files routed through existing Endurain upload path
- [x] TASK-004: Shared dedup confirmed — `fit_file_type` field distinguishes Activity from Monitoring
- [x] TASK-005: 13 automated tests added across both rounds, including real workflow seam coverage for selection, upload routing, disabled Endurain no-op copy behavior, and failure-path disabling
- [x] TASK-006: README and architecture documentation updated

## Files Modified

| Path | Changes | Lines |
|------|---------|-------|
| `src/Storage.h` | Added `IsMonitoringFileType()`, `IsEndurainUploadEligible()`, `FileTypeName()` inline functions | +30 |
| `src/fit-sync-usb.cpp` | Delegated post-parse copy/upload orchestration to the shared workflow seam while preserving CLI behavior and logging | ~20 changed |
| `src/UsbSyncWorkflow.h` | Added shared workflow seam declarations for post-parse copy routing and injectable Endurain upload behavior | new |
| `src/UsbSyncWorkflow.cpp` | Implemented copy selection, local write, upload routing, and failure-path state handling for tests and production reuse | new |
| `src/EndurainTests.cpp` | Added 8 workflow/regression tests plus test utilities for temp HOME directories and callback-driven upload fakes | +200 |
| `readme.md` | Updated Endurain section: "Activity" -> "Activity and Monitoring" | 1 line |
| `architecture.md` | Updated processing flow, Endurain section, dedup description; removed Monitor future-work section | ~25 changed |

## Files Created

None.

## Code Quality Validation

- [x] TDD red state verified: `make endurain-tests` failed first with `fatal error: UsbSyncWorkflow.h: No such file or directory`
- [x] Compilation: `make fit-sync-usb` passes on Debian 13
- [x] Compilation: `make endurain-tests` passes on Debian 13
- [x] Tests: `./endurain-tests` and `make test` — all 17 tests pass (4 original + 5 helper/dedup tests from the first round + 8 workflow seam/regression tests from the QA follow-up)
- [x] Cleanup: `make clean` run after verification to remove generated artifacts
- [x] No new dependencies, libraries, or config keys introduced
- [x] CLI interface unchanged (CON-004)
- [x] Service files unchanged (CON-004)

## Value Statement Validation

**Original**: "As an athlete, I want my daily health data from `GARMIN/Monitor` to be uploaded to Endurain automatically, so that my complete health picture is available in my own infrastructure alongside my training activities."

**Implementation delivers**: The default production sync path now copies both Activity and Monitoring FIT files. When Endurain is configured, Monitoring files are uploaded through the same authenticated endpoint and deduplicated in the shared SQLite DB. Failures in Monitoring upload do not block Activity upload or local copy.

## TDD Compliance

| Function/Class | Test File | Test Written First? | Failure Verified? | Failure Reason | Pass After Impl? |
|----------------|-----------|---------------------|-------------------|----------------|------------------|
| `IsMonitoringFileType()` | `EndurainTests.cpp` | Yes | Yes | undeclared identifier | Yes |
| `IsEndurainUploadEligible()` | `EndurainTests.cpp` | Yes | Yes | undeclared identifier | Yes |
| `FileTypeName()` | `EndurainTests.cpp` | Yes | Yes | undeclared identifier | Yes |
| `EndurainUploadWorkflow` | `EndurainTests.cpp` | Yes | Yes | `UsbSyncWorkflow.h: No such file or directory` | Yes |
| `ProcessParsedFitFile()` | `EndurainTests.cpp` | Yes | Yes | `UsbSyncWorkflow.h: No such file or directory` | Yes |
| `ShouldCopyFitFile()` | `EndurainTests.cpp` | Yes | Yes | `UsbSyncWorkflow.h: No such file or directory` | Yes |

## Test Coverage

### Unit Tests (EndurainTests.cpp)

| Test | Covers | TASK |
|------|--------|------|
| `TestIsMonitoringFileType` | All 3 monitoring types positive, 4 non-monitoring types negative | TASK-001, TASK-005 |
| `TestIsEndurainUploadEligible` | Activity+3 monitoring positive, 4 other types negative | TASK-002, TASK-005 |
| `TestFileTypeName` | Human-readable names for Activity, Monitoring variants, Workout | TASK-003, TASK-005 |
| `TestUploadStateStoreDeduplicatesMonitoringRecords` | Monitoring record insert and dedup lookup | TASK-004, TASK-005 |
| `TestUploadStateStoreDistinguishesActivityFromMonitoring` | Activity and Monitoring with same serial/time/name are distinct | TASK-004, TASK-005 |
| `TestProcessParsedFitFileCopiesActivityAndMonitoringByDefault` | Production-faithful default copy selection through the extracted post-parse workflow seam | TASK-001, TASK-005 |
| `TestProcessParsedFitFileRoutesMonitoringUploadAndPreservesActivityUpload` | Real upload routing for both Activity and Monitoring through the shared workflow seam | TASK-002, TASK-003, TASK-005 |
| `TestProcessParsedFitFileDisabledEndurainStillCopiesMonitoring` | Endurain-disabled no-op behavior while preserving local copy eligibility | TASK-001, TASK-003, TASK-005 |
| `TestUploadWorkflowAuthFailureDoesNotBlockLaterCopies` | Authentication failure disables uploads for the run without blocking later file copies | TASK-003, TASK-005 |
| `TestUploadWorkflowTransientUploadFailureDoesNotDisableLaterUploads` | A transient upload error logs and returns without disabling later uploads in the same run | TASK-003, TASK-005 |
| `TestUploadWorkflowStateReadFailureDisablesLaterUploads` | State DB read failure disables later uploads before authentication occurs | TASK-004, TASK-005 |
| `TestUploadWorkflowStateWriteFailureDisablesLaterUploads` | State DB write failure disables later uploads after the first copy/upload attempt | TASK-004, TASK-005 |
| `TestBaseNameReturnsBareFilename` | Regression-proof basename behavior for bare filenames and full paths | TASK-005 |

### Existing Tests (unchanged, verify no regression)

| Test | Status |
|------|--------|
| `TestParseEndurainConfigTextDefaults` | Pass |
| `TestLoadEndurainConfigRejectsWorldReadableFile` | Pass |
| `TestUploadStateStoreDeduplicatesRecords` | Pass |
| `TestParseEndurainAccessToken` | Pass |

## Test Execution Results

```
$ cd src && make endurain-tests
EndurainTests.cpp:13:10: fatal error: UsbSyncWorkflow.h: No such file or directory

$ cd src && make fit-sync-usb
Creating fit-sync-usb ...

$ cd src && make endurain-tests && ./endurain-tests
Creating endurain-tests ...
Endurain tests passed

$ cd src && make fit-sync-usb endurain-tests && ./endurain-tests && make test && make clean
Creating fit-sync-usb ...
Creating endurain-tests ...
Endurain tests passed
Endurain tests passed
```

Debian 13 verification passed. The final clean run removed generated artifacts after the build/test pass.

## Outstanding Items

- USER-TASK-001: Manual validation on target Linux/device environment with real Monitoring FIT file (requires physical device)
- TEST-004/TEST-005: Integration tests against a real Endurain instance or controlled HTTP stub remain open; the current follow-up closes the workflow decision and failure-routing gaps without a live service
- Manual target-device validation remains useful for confirming end-to-end upload acceptance of real Monitoring FIT files

## Next Steps

1. Code Review gate
2. QA gate
3. UAT gate
