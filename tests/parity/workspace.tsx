import { createRoot } from "react-dom/client";
import type { ServerSessionState } from "@choreo/api";
import type { ServerVariable } from "@choreo/document";
import ServerWorkspace from "../../src/ServerWorkspace";
import { serverSession } from "../../src/document/ServerSessionStore";

const quantity = { exp: "1", val: 1 };
const running = new URLSearchParams(window.location.search).has("running");
const stopPoint = new URLSearchParams(window.location.search).has("stop");
const pointAt = new URLSearchParams(window.location.search).has("point");
const generated = new URLSearchParams(window.location.search).has("generated");
const failMutation = new URLSearchParams(window.location.search).has("fail");
const beforeStart = new URLSearchParams(window.location.search).has("before");
const afterEnd = new URLSearchParams(window.location.search).has("after");
const turn = new URLSearchParams(window.location.search).has("turn");
const commands = new URLSearchParams(window.location.search).has("commands");
const unsaved = new URLSearchParams(window.location.search).has("unsaved");
const saveBlocked = new URLSearchParams(window.location.search).has(
  "save-blocked"
);
const gradient = new URLSearchParams(window.location.search).has("gradient");
const zeroSpeed = new URLSearchParams(window.location.search).has("zero-speed");
const poses = new URLSearchParams(window.location.search).has("poses");
const failPoseAssignment = new URLSearchParams(window.location.search).has(
  "fail-pose-assignment"
);
const preview = new URLSearchParams(window.location.search).has("preview");
const codegen = new URLSearchParams(window.location.search).has("codegen");
let state: ServerSessionState = {
  connected: true,
  loading: false,
  error: null,
  lastEvent: null,
  status: {
    open: true,
    projectId: "project",
    revision: 1,
    dirty: false,
    hasProjectPath: !unsaved,
    projectDirectory: unsaved ? null : "C:\\Projects\\Example",
    persistenceBlocked: saveBlocked,
    generations: running
      ? [
          {
            operationId: "job",
            trajectoryId: "trajectory",
            status: "running",
            revision: 1,
            progress: preview
              ? {
                  message: "diagnostic",
                  data: {},
                  samples: [2, 4].map((x, time) => ({
                    time,
                    pose: {
                      translation: { x, y: 1 },
                      rotation: { radians: 0 }
                    },
                    velocity: { vx: 1, vy: 0, omega: 0 },
                    acceleration: { ax: 0, ay: 0, alpha: 0 }
                  }))
                }
              : null
          }
        ]
      : []
  },
  snapshot: {
    revision: 1,
    project: {
      uuid: "project",
      name: "Test project",
      version: 4,
      type: "Differential",
      variables: poses
        ? {
            variables: {
              pose: {
                name: "start",
                namespacePath: "field",
                expression: "Pose2d(3 m, 2 m, 0 rad)",
                type: "Pose2d",
                value: {
                  translation: { x: 3, y: 2 },
                  rotation: { radians: 0 }
                }
              }
            },
            order: ["pose"]
          }
        : { variables: {}, order: [] },
      config: {
        mass: quantity,
        inertia: quantity,
        gearing: quantity,
        radius: quantity,
        cof: quantity,
        wheels: { differential: { trackwidth: quantity } },
        bumpers: {
          exp: "[]",
          val: {
            vertices: generated
              ? [
                  { x: -0.5, y: -0.5 },
                  { x: 0.5, y: -0.5 },
                  { x: 0.5, y: 0.5 },
                  { x: -0.5, y: 0.5 }
                ]
              : []
          }
        },
        motor: {
          freeSpeed: zeroSpeed ? { exp: "0", val: 0 } : quantity,
          stallTorque: quantity,
          kT: quantity,
          kV: quantity,
          supplyLimit: quantity,
          statorLimit: quantity
        }
      },
      codegen: codegen
        ? {
            root: "../src/main/java/frc/robot",
            genVars: true,
            genTrajData: true,
            useChoreoLib: false
          }
        : {}
    },
    trajectories: [
      {
        uuid: "trajectory",
        name: "Test path",
        params: {
          targetDt: quantity,
          constraints: [
            {
              uuid: "constraint",
              from: "first",
              data: stopPoint
                ? { type: "StopPoint" }
                : pointAt
                  ? {
                      type: "PointAt",
                      x: quantity,
                      y: quantity,
                      tolerance: quantity,
                      flip: false
                    }
                  : { type: "MaxLinearVelocity", max: quantity },
              enabled: true
            }
          ],
          waypoints: [
            {
              uuid: "waypoint",
              pose: {
                exp: "Pose2d(1 m, 1 m, 0 rad)",
                val: {
                  translation: { x: 1, y: 1 },
                  rotation: { radians: 0 }
                }
              },
              intervals: 10,
              split: false,
              fixTranslation: true,
              fixHeading: true,
              overrideIntervals: false
            },
            ...(generated
              ? [
                  {
                    uuid: "waypoint-2",
                    pose: {
                      exp: "Pose2d(8 m, 1 m, 0 rad)",
                      val: {
                        translation: { x: 8, y: 1 },
                        rotation: { radians: 0 }
                      }
                    },
                    intervals: 10,
                    split: false,
                    fixTranslation: true,
                    fixHeading: true,
                    overrideIntervals: false
                  }
                ]
              : [])
          ]
        },
        events: [
          {
            uuid: "marker",
            name: "Marker",
            ...(commands
              ? {
                  event: {
                    type: "sequential" as const,
                    data: {
                      commands: [
                        { type: "named" as const, data: { name: "Intake" } },
                        {
                          type: "wait" as const,
                          data: { waitTime: { exp: "1 s", val: 1 } }
                        }
                      ]
                    }
                  }
                }
              : {}),
            from: {
              target: "first",
              targetTime: generated ? 3 : null,
              offset: generated
                ? beforeStart
                  ? { exp: "-10 s", val: -10 }
                  : afterEnd
                    ? { exp: "20 s", val: 20 }
                    : { exp: "2 s", val: 2 }
                : quantity
            }
          },
          ...(generated
            ? [
                {
                  uuid: "unresolved",
                  name: "Unresolved",
                  from: {
                    target: "first" as const,
                    targetTime: null,
                    offset: { exp: "0 s", val: 0 }
                  }
                }
              ]
            : [])
        ],
        snapshot: generated
          ? {
              waypoints: [
                { uuid: "waypoint", type: "full" },
                { uuid: "waypoint-2", type: "full" }
              ]
            }
          : null,
        output: generated
          ? {
              splits: gradient ? [0, 1] : [0],
              waypoints: [0, 10],
              trajectory: {
                samples: (gradient ? [0, 5, 10] : [0, 10]).map((time) => ({
                  time,
                  pose: {
                    translation: { x: time, y: 1 },
                    rotation: {
                      radians: turn
                        ? ((time === 0 ? 170 : -170) * Math.PI) / 180
                        : 0
                    }
                  },
                  velocity: { vx: 1, vy: 0, omega: 0 },
                  acceleration: { ax: 0, ay: 0, alpha: 0 }
                }))
              }
            }
          : null
      }
    ]
  }
};

if (generated && state.snapshot) {
  const trajectory = state.snapshot.trajectories[0];
  trajectory.snapshot = structuredClone(trajectory.params);
  if (trajectory.output) {
    trajectory.output.waypoints = [0, 10];
  }
}

if (
  new URLSearchParams(window.location.search).has("name-collisions") &&
  state.snapshot
) {
  const trajectory = state.snapshot.trajectories[0];
  state.snapshot.trajectories.push(
    { ...trajectory, uuid: "existing-new", name: "NewPath" },
    { ...trajectory, uuid: "existing-copy", name: "Test path_copy1" }
  );
}

if (
  new URLSearchParams(window.location.search).has("empty") &&
  state.snapshot
) {
  state.snapshot.trajectories[0].params.waypoints = [];
}

const mutations: { path: string; body: unknown }[] = [];
const listeners = new Set<() => void>();

Object.assign(serverSession, {
  getSnapshot: () => state,
  subscribe: (listener: () => void) => {
    listeners.add(listener);
    return () => listeners.delete(listener);
  },
  start: () => {},
  stop: () => {},
  selectTrajectory: async () => {},
  getRobotMetrics: async (
    projectId: string,
    driveType: string,
    config: { mass: { exp: string } }
  ) => {
    document.body.dataset.robotMetricsRequest = JSON.stringify({
      projectId,
      driveType,
      mass: config.mass.exp
    });
    if (config.mass.exp === "invalid") {
      throw new Error("Invalid mass expression");
    }
    return {
      tractionAcceleration: 9.81,
      motorAcceleration: 5,
      floorSpeed: config.mass.exp === "2 kg" ? 2 : 1,
      floorAcceleration: 5,
      angularSpeed: 3,
      angularAcceleration: 4
    };
  },
  cancelGeneration: async () => {
    if (state.status) {
      state = { ...state, status: { ...state.status, generations: [] } };
      listeners.forEach((listener) => listener());
    }
  },
  save: async (path?: string) => {
    document.body.dataset.saveRequested = "true";
    if (path !== undefined) {
      document.body.dataset.savedProjectPath = path;
    }
    return "save";
  },
  mutate: async (
    path: string,
    _method: string,
    body: unknown,
    _contentType: string,
    expectedRevision?: number
  ) => {
    if (failMutation) {
      throw new Error("Unable to add event marker");
    }
    if (failPoseAssignment && path.includes("/waypoints/")) {
      throw new Error("Waypoint is locked");
    }
    document.body.dataset.mutated = "true";
    document.body.dataset.mutation = JSON.stringify(body);
    mutations.push({ path, body });
    document.body.dataset.mutations = JSON.stringify(mutations);
    if (poses && state.snapshot && path.endsWith("/project")) {
      const patch = body as {
        variables: {
          variables: Record<string, ServerVariable>;
          order: string[];
        };
      };
      state.snapshot.project.variables.variables = {
        ...state.snapshot.project.variables.variables,
        ...patch.variables.variables
      };
      state.snapshot.project.variables.order = patch.variables.order;
      state.snapshot.revision++;
    }
    if (expectedRevision !== undefined) {
      document.body.dataset.expectedRevision = String(expectedRevision);
    }
  },
  undo: async () => {
    throw new Error("Unable to undo");
  }
});

createRoot(document.getElementById("root")!).render(<ServerWorkspace />);
