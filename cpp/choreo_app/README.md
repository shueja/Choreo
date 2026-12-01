# C++ App Document Store

This project provides `choreo::document_app`, the app-only document store. It
depends on the robot-safe `choreo::document_core`, `wpilib-expression`, and
Immer. The public headers retain the `choreo/document/` include paths.

From the repository root, configure, build, and test with a C++23 compiler
supported by WPILib:

```powershell
cmake -S .\cpp\choreo_app -B .\cpp\choreo_app\build -G Ninja
cmake --build .\cpp\choreo_app\build
ctest --test-dir .\cpp\choreo_app\build --output-on-failure
```

By default the build uses the repository's document and expression projects.
Pass `-DCHOREO_APP_USE_INSTALLED_DEPENDENCIES=ON` and set `CMAKE_PREFIX_PATH`
to use their installed packages instead. An existing `choreo::document_core`
or `wpilib::expression` target is reused when composing a parent build.

`DocumentStore` evaluates editable expressions before publishing a snapshot,
supports undo and redo, and persists or reloads project and trajectory files.
Use the store from one writer thread; it does not provide synchronization.
Variable renames update editable expressions atomically. Subscribers receive
ordered snapshots after successful changes. Exceptions from subscribers are
collected by `TakeNotificationErrors` and do not roll back a committed change.

`SaveFiles` writes each file atomically and reports failures per file; saving
multiple files is not an atomic transaction. `ReloadFiles` reads and validates
the complete set before replacing the snapshot. Paths are keyed by trajectory
UUID. Dirty state is tracked per file and returns to clean when undo restores
the saved contents. `evaluation::EvaluationError` provides the affected
object ID and field.

The server generates Java files from its evaluated snapshot. Generation checks
the project revision and directory, serializes with edits, and only cleans up
obsolete output roots previously observed in the current session. It refuses to
overwrite or remove files without Choreo's generated-file markers.

When `wpinet` is available, the in-tree `choreo::generation_process` target
provides a subprocess handoff: it starts a generator with evaluated snapshot
files and can commit a successful, non-stale result as one undoable store
update. The originating store must outlive the process, and `Poll`, `Wait`, and
`CommitResult` must run on its owning thread. Cancellation force-terminates the
child; an optional progress URL is passed through but progress forwarding is not
implemented. This target is not yet installed, and the store does not provide
the server's durable multi-file commit contract. See `../../generator/README.md`
for the process boundary.

When `wpinet` is available, the `choreo_server` executable composes
`ApiServer` and `ApplicationApi`. It binds to `127.0.0.1`, defaults to an
ephemeral port, and prints one JSON readiness record to stdout:

```text
{"type":"ready","url":"http://127.0.0.1:PORT"}
```

Pass the Vite output directory with `--web-root PATH` to serve its static
assets, load a project before the server reports readiness with
`--project PATH`, and configure an optional generator path with
`--generator PATH`. The server opens its localhost URL in the default browser
after printing the readiness record; pass `--no-browser` for headless use.
Repeat `--allowed-origin ORIGIN` to permit cross-origin UI clients. The default
Vite output directory is `dist`. The browser UI creates a new in-memory Swerve
project when no project is open. On Windows, Open Project and the first Save
use native file dialogs owned by `choreo_server`; the new project is not
written until a save location is selected. Other hosts must provide
`ProjectPathPrompt` and `promptForSavePath` callbacks or use `--project PATH`
to open an existing project at startup. Stop the process with Ctrl+C or
SIGTERM.

### UI Development With Hot Reload

From the repository root, start Vite and the built Choreo server with one command:

```text
pnpm dev:server
```

The task uses the executable in `cpp/choreo_app/build-clangcl` or on `PATH`.
Set `CHOREO_SERVER_BIN` to the executable path for another build. Additional
arguments go to Choreo, for example `pnpm dev:server --project PATH`.
Choreo opens its URL in the browser; pass `--no-browser` to open it yourself.
Stop both processes with Ctrl+C. Choreo serves the page, API, and events, while
Vite applies edits live from `127.0.0.1:1420`. Stop any standalone Vite task
using that port before starting this task. No frontend rebuild,
server restart, or `--allowed-origin` flag is needed for frontend source edits.
Reload the page manually after editing the development HTML shell itself.
For a normal build, use `pnpm build:web` and launch with `--web-root dist`.

### API Events

The `/api/v1/events` WebSocket publishes transient `document.changed` events
with the active `projectId` and committed `revision`, `session.persistence`
events when asynchronous writes finish, and a `session.closed` event when the
active document closes. Document mutations publish their in-memory revision
before writing named project files; persistence failures are reported in a
`session.persistence` event and reflected by `persistenceBlocked` in session
status. Events are not replayed after a disconnect. A client should connect to
the WebSocket before fetching
`/api/v1/snapshot`, apply that snapshot, then refresh it when it receives a
newer revision or a session event; after reconnecting, fetch a fresh snapshot
because revisions and missed events are not retained as a transport log.
`GET /api/v1/session/status` reports whether a session is open, its published
revision, whether its document differs from persisted files, and whether a
failed write is blocking further mutations. It also reports the current project
directory, or null until a save path is assigned.
It also reports queued and running generations and their latest progress.
Decoded trajectory preview samples remain available in the job's progress
after later diagnostic messages, so clients can restore previews on reconnect.

When `wpinet` is available, separate CTest cases cover the test-child handoff
and real-generator differential, swerve, and split scenarios. Set
`CHOREO_GENERATOR_TEST_EXECUTABLE` to the built generator's full path before
running CTest; without it, the real-generator cases are reported as skipped.
See [tests/README.md](tests/README.md) for the test inventory and run commands.

The `choreo-document-app` install component exports the app target and its
headers. Its consumers also need the installed shared document,
wpilib-expression, LLNL units, WPILib, and wpilib-extras packages.