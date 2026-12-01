# Desktop UI Parity Plan

## Goal and scope

Reproduce the desktop user experience of `origin/main` at
`e25a6c84b66acb5a463dcadd1eee2b4f82fcd968` on `port-2026-ui`, using the new
document schema, `wpilib-expression`, server API, and separate generator.
The reference checkout is the detached worktree at
`C:\Users\jashu\git\Choreo-2026-reference-main`. Do not convert existing file
formats as part of this work. Defer ChoreoLib integration tests until ChoreoLib
is ported.

## Milestones

### 1. Inventory parity

- Catalog reference desktop workflows, controls, shortcuts, settings, and
visible behavior. Compare them with the current server-backed interface.
- Track each item to a passing behavioral test or an agreed exception.
Address parity exceptions as they arise.

### 2. Restore project and editing workflows

- Restore project and robot settings, path management, waypoints, constraints,
event markers, variables, field interactions, playback, and shortcuts.
- Use the new schema and server API as the source of document state. Evaluate
expressions through `wpilib-expression`; preserve expressions during edits.
Remove obsolete MathJS usage as the affected code is ported.
- Preserve data and surface validation, persistence, and recovery failures.
Use native file dialogs where possible.

### 3. Complete generation and server integration

- Integrate the separate generator with server-owned job state, progress,
cancellation, errors, result validation, and persistence. The server is the
source of truth for queued and running jobs and their latest progress; restore
that state after a client reconnects.
- Use `max(1, available CPUs - 2)` workers. Allow multiple trajectories to
generate concurrently.
- Capture parameters when a job is queued. Replace duplicate queued requests.
Cancel a queued or running job if its captured parameters change, including
robot configuration and precisely tracked shared variable dependencies.
- Order the queue FIFO, prioritizing the currently selected trajectory.
Reprioritize on selection changes without interrupting running jobs, and
prevent starvation.
- Allow users to cancel queued and running jobs. A queued trajectory remains
editable; edits that change its parameters cancel its job. A trajectory being
generated is not editable, but users may select and view it and its features
and use playback. Other trajectories remain editable.
- Prevent cancellation and input-change races from committing invalid results.
Discard partial results on cancellation or failure, preserve the last
successful trajectory, and show the outcome.
- Cancel jobs when switching projects.

### 4. Complete application lifecycle and delivery

- On application close, cancel jobs, wait for cleanup, and perform a final save.
If saving fails, require explicit exit without saving. For a project without a
save location, prompt for one; if the dialog is cancelled, exit without saving.
Forced termination cannot guarantee a final save.
- Add packaged-application smoke tests for server and generator startup and
release checks on supported desktop platforms.

### 5. Verify acceptance

- All inventoried parity items pass their behavioral tests or have an agreed
exception.
- Playwright desktop UI behavior tests pass; do not require screenshot
comparisons. Cover representative authoring, editing, playback, save/reopen,
and generation workflows.
- Focused server and generator tests pass for queueing, priority and fairness,
worker limits, precise dependency invalidation, locks, progress, reconnects,
cancellation races, failures, project switching, and shutdown.
- Verify that generated results are committed only when valid and current.
Defer ChoreoLib integration tests.

## Implementation and documentation

- Keep code organized across focused files; use helpers and utility functions
where useful.
- Provide terse notes describing needed documentation changes for a human
author, rather than writing AI-generated end-user documentation.

## Inventory status

This inventory is incomplete; unlisted reference workflows still require review.

| Reference workflow | Status and evidence |
| --- | --- |
| Event-marker command trees and wait expressions | Native document/API tests and independent `tests/parity/workspace.spec.mjs` and `real-session.spec.mjs` cover editing, evaluation, generation, persistence, and direct target timestamps when an event marker is placed on a current generated waypoint. |
| Waypoint placement and field navigation | Independent `tests/parity/workspace.spec.mjs` covers single-click placement, Escape, panning, zoom controls, and shortcuts. |
| Waypoint ordering and project reopen | Waypoints support keyboard and pointer drag reordering with revision-checked updates and generation locking. Independent and real-server tests cover reordering, reopening the same project, and stale in-flight snapshots. |
| Waypoint clipboard and keyboard shortcuts | Copy/paste preserves new-schema expressions, inserts after the selected waypoint, and respects editing locks and text selection. Reference clipboard payloads combine x, y and heading expressions into a pose; the native evaluator validates them without changing project files. Independent browser and real-server tests cover insertion, reference expressions and invalid payloads; browser tests also cover navigation and creation shortcuts. Reference expressions unsupported by the native evaluator are rejected explicitly. |
| Project save, reopen, and history | Native API tests cover unsaved projects, conflicting files, save failures, undo/redo, and reopening; the real-server workflow covers authoring, saving, and reopening. |
| Save status and retry | The sidebar distinguishes an unnamed project from a saved one and provides save and blocked-save retry actions; the main menu also reports blocked saves. Independent browser tests cover browser and desktop save actions and retry. |
| Trajectory names | New trajectories use a Java-compatible `NewPath` name and copies use the reference's unique `_copyN` suffix. Renaming rejects duplicate and invalid identifiers. Independent browser and real-server tests cover naming collisions, repeated duplication, validation, and Enter-to-save. Existing trajectory names are not converted. |
| Generation queue and editing locks | Native API tests cover concurrent jobs, queue reprioritization, dependency invalidation, editing locks, cancellation, and persistence failures; independent browser tests cover generation previews and locked editing. |
| Pose variables | Independent browser and real-server tests cover assigning and creating pose variables, preserving waypoint expressions, and reporting assignment failures. |
| Trajectory playback | Independent browser tests cover interpolation, scrubbing, looping, and generated waypoint and event marks on the timeline; the real-server workflow covers generated-path playback and timeline marks. |
| Per-path target interval (`dt`) | The path options expose the expression-backed interval and disable editing during generation. Native tests reject nonpositive intervals and excessive interval counts; independent browser and real-server tests cover editing, validation, and generation. |
| Robot settings and theoretical metrics | The supported drive types match the document schema. Server-side `wpilib-expression` evaluation provides traction and motor acceleration limits, floor speed and acceleration, and angular speed and acceleration for edited robot settings. Native, independent browser, and real-server tests cover draft evaluation and invalid inputs. |
| Flipped trajectory view | Independent `tests/parity/workspace.spec.mjs` covers mirrored marker display and selection. |
| Focused waypoint range | Independent `tests/parity/workspace.spec.mjs` covers narrowing the range and restoring all waypoints. |
| Trajectory color gradients | Uses the reference gradient functions with the server sample format; independent browser tests cover velocity, split colors, persistence, and invalid speed. |
| Live generation previews | Native API tests cover both drivetrain sample formats, retention across diagnostic updates, and malformed previews; independent browser tests cover reconnect display and cancellation fallback. |
| Export diagnostic report and project-location actions | Diagnostic archives preserve the current server snapshot and desktop logs, including server stderr. Independent browser tests cover export errors, directory actions, and Save As; native API tests cover directory changes. |
| Java code generation | The C++ server generates Java from its revision-checked snapshot, including trajectory splits, geometry and supported quantity dimensions; unsupported dimensions are reported explicitly. Focused native tests cover rendering, cleanup, unsafe files and revision checks; independent browser tests cover scheduling, retries and final handoff. A real-server prepared-shutdown workflow generates both files, which compiled against isolated WPILib stubs. Actual desktop-host execution remains unverified. |
| Additional constraint types | Paused at the user's request; constraints are subject to change. |
| Native desktop close and installed application | The rebuilt Windows x64 installer's extracted sidecars passed an end-to-end workflow including waypoint copy/paste, prepared shutdown and native Java generation. Actual GUI close and installed-application behavior remain unverified. |
| Other desktop packaging and release checks | macOS, Linux, and Windows ARM remain unverified on their target platforms. GitHub CI could not be inspected because authentication returned HTTP 401. |

Documentation author notes: describe event-marker command editing, waypoint
placement, field navigation, focus and gradients, diagnostic export, and the
desktop close/save workflow, per-path target intervals, and Java code-generation
settings and errors. Describe theoretical robot metrics and invalid-input
feedback in robot settings.
Describe waypoint copy/paste and its new-schema clipboard compatibility, and
the waypoint keyboard shortcuts.
