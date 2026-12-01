# Generator Process Boundary

`generator` is the C++ trajectory-generation executable. The native server
starts and owns it as a subprocess through the handoff in `cpp/choreo_app`.

## Command-line generation

The bundled `generator` replaces `choreo-cli`. Generate all trajectories next
to a project or select trajectories by their displayed name or filename without
`.traj`:

```text
generator --chor path/to/Project.chor --generate --all-trajectory
generator --chor path/to/Project.chor --generate --trajectory First,Second
```

`--trajectory` can also be repeated. The generator evaluates project
expressions, solves each selected trajectory in a separate worker subprocess,
and replaces their `.traj` files. Concurrent workers use the same default limit
as the desktop. If Java generation is configured, it refreshes the generated Java files
using all trajectories in the project directory. A failed operation returns a
nonzero exit status; output files are individually atomic, not a single
transaction. Do not edit the project concurrently.

This mode uses the current document schema; it does not migrate files from the
legacy Rust CLI schema. Keep the native runtime libraries distributed with the
generator available to the system dynamic loader. The separate `--chor`,
`--trajectory PATH`, `--output PATH` worker interface remains available for
the desktop server and expects already-evaluated snapshots.

```mermaid
flowchart LR
  subgraph App["Main app process"]
    Store["Document store and expression evaluation"]
    Manager["Generation operation and child lifecycle"]
    Commit["Validate, persist, and publish result"]
    Store --> Manager
    Manager --> Commit
  end
  subgraph Child["Generator subprocess"]
    Input["Read evaluated input snapshot"]
    Solve["Convert inputs and solve"]
    Result["Return progress and candidate result"]
    Input --> Solve --> Result
  end
  Manager -->|"Snapshot and operation context"| Input
  Result -->|"Progress and candidate, not a commit"| Manager
```

## Main App Responsibilities

- Own the active document, evaluate expressions, and select an immutable project
  and trajectory snapshot for each generation operation.
- Start and reap the generator, associate it with an operation and input
  revision, forward bounded progress, handle cancellation and process failure,
  and clean up children on shutdown.
- Check the result and input revision, decide whether it is stale, and persist
  and publish accepted changes through the document commit lane. The app owns
  undo/redo and user-visible operation status.

These responsibilities belong to the app/server integration, not the shared
`choreo::document_core` library. `choreo::generation_process` provides an
in-tree WPILib-based child process and snapshot handoff when `wpinet` is
available. It does not provide the required durable multi-file commit.

## Generator Responsibilities

- Validate generation inputs, map document values to Trajopt types, build the
  optimization problem, solve it, and convert samples to WPILib types.
- In worker mode, return intermediate progress and a candidate trajectory
  result without deciding whether it is committed.
- Keep process-specific input/output and progress transport separate from the
  conversion and solving logic so they can be tested independently.

The current code places CLI and file I/O plus result assembly in
`src/main.cpp`, argument parsing in `src/cli_parser.cpp`, segment preparation in
`src/split_to_segments.cpp`, progress transport in
`src/progress_update_sender/`, and conversions and solving in `include/`. The app writes temporary
input snapshots and reads a temporary `--output` after a successful child exit;
it rejects stale or mismatched results and commits the complete trajectory as
one store update. The optional progress URL is passed through to the child;
progress receiving and forwarding are not implemented by the handoff. Its
complete-trajectory WebSocket message is a candidate, not an app commit
acknowledgment. The app must not give it authoritative output paths.

The handoff must be polled or waited on and committed on the store's owning
thread. Cancellation currently force-terminates the child. Temporary files are
removed on destruction; abrupt process exit can leave them behind. Operation
IDs, bounded progress forwarding, graceful cancellation, crash cleanup, and a
durable commit protocol remain to be designed.