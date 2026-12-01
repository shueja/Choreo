import {
  Add,
  CloudDone,
  CloudOff,
  DragIndicator,
  FolderOpen,
  MoreVert,
  Polyline,
  Route,
  ShapeLine,
  TableChart
} from "@mui/icons-material";
import {
  Alert,
  Button,
  Checkbox,
  CircularProgress,
  Dialog,
  DialogActions,
  DialogContent,
  DialogTitle,
  FormControl,
  FormControlLabel,
  IconButton,
  InputLabel,
  Menu,
  MenuItem,
  Select,
  TextField,
  Tooltip
} from "@mui/material";
import {
  CSSProperties,
  ReactNode,
  useEffect,
  useRef,
  useState,
  useSyncExternalStore
} from "react";
import { createPortal } from "react-dom";
import hotkeys, { type KeyHandler } from "hotkeys-js";
import { invoke, isTauri } from "@tauri-apps/api/core";
import { open, save } from "@tauri-apps/plugin-dialog";
import ServerFieldCanvas from "./components/field/ServerFieldCanvas";
import type { ServerPathGradient } from "./components/field/svg/ServerGeneratedPath";
import ServerRobotConfigEditor from "./components/config/ServerRobotConfigEditor";
import ServerExpressionInput from "./components/input/ServerExpressionInput";
import KeyboardShortcutsPanel from "./components/config/KeyboardShortcutsPanel";
import { PathGradients } from "./components/config/robotconfig/PathGradient";
import ServerFieldControls from "./components/field/ServerFieldControls";
import ServerPathAnimationPanel from "./components/field/ServerPathAnimationPanel";
import ServerWaypointEditor from "./components/field/ServerWaypointEditor";
import ServerConstraintEditor from "./components/sidebar/ServerConstraintEditor";
import ServerEventMarkerEditor from "./components/sidebar/ServerEventMarkerEditor";
import ServerVariablesPanel from "./components/sidebar/ServerVariablesPanel";
import ServerAppMenu from "./ServerAppMenu";
import {
  SERVER_WAYPOINT_TYPE_DEFAULT,
  SERVER_VIEW_LAYER_DEFAULTS,
  ServerViewLayers,
  ServerWaypointType
} from "./components/field/ServerViewLayers";
import ServerNavbar from "./components/navbar/ServerNavbar";
import ServerSidebar, {
  ServerConstraintType
} from "./components/sidebar/ServerSidebar";
import type { EventMarkerEdit } from "@choreo/api";
import type {
  ServerConstraintDocument as ConstraintDocument,
  ServerEventMarkerDocument as EventMarkerDocument,
  ProjectDocument,
  ServerCodeGenConfig,
  ServerRobotConfig,
  ServerVariable,
  ServerWaypoint as Waypoint,
  TrajectoryDocument
} from "@choreo/document";
import { serverSession } from "./document/ServerSessionStore";
import { isValidIdentifier } from "./document/path/NameIsIdentifier";
import { javaCodegen } from "./document/JavaCodegen";
import { sample } from "./util/MathUtil";
import LocalStorageKeys from "./util/LocalStorageKeys";
import {
  literalWaypointComponents,
  replaceLiteralWaypointComponent
} from "./util/WaypointDragEligibility";
import styles from "./ServerWorkspace.module.css";

const TRAJECTORY_SCHEMA_VERSION = 4;
const FEATURE_MIN_WIDTH = 260;
const FEATURE_MAX_WIDTH = 560;
const VARIABLES_MIN_WIDTH = 320;
const VARIABLES_MAX_WIDTH = 800;

interface FloatingFeaturePanelProps {
  container: HTMLElement | null;
  title: string;
  initialX: number;
  wide?: boolean;
  children: ReactNode;
}

function FloatingFeaturePanel({
  container,
  title,
  initialX,
  wide = false,
  children
}: FloatingFeaturePanelProps) {
  const panelRef = useRef<HTMLDivElement>(null);
  const drag = useRef<{
    x: number;
    y: number;
    left: number;
    top: number;
  } | null>(null);
  const [position, setPosition] = useState({ x: initialX + 12, y: 12 });

  function boundedPosition(x: number, y: number) {
    const panel = panelRef.current;
    if (!container || !panel) {
      return { x, y };
    }
    return {
      x: Math.max(0, Math.min(x, container.clientWidth - panel.offsetWidth)),
      y: Math.max(0, Math.min(y, container.clientHeight - panel.offsetHeight))
    };
  }

  useEffect(() => {
    const panel = panelRef.current;
    if (!container || !panel) {
      return;
    }
    const observer = new ResizeObserver(() => {
      setPosition((current) => {
        const next = boundedPosition(current.x, current.y);
        return next.x === current.x && next.y === current.y ? current : next;
      });
    });
    observer.observe(container);
    observer.observe(panel);
    return () => observer.disconnect();
  }, [container]);

  if (!container) {
    return null;
  }

  return createPortal(
    <div
      ref={panelRef}
      className={`${styles.featureEditorPanel} ${wide ? styles.constraintEditorPanel : ""}`}
      style={{ left: position.x, top: position.y }}
    >
      <div
        className={styles.featureEditorHeader}
        role="button"
        tabIndex={0}
        aria-label={`Move ${title} panel`}
        onPointerDown={(event) => {
          if (event.button !== 0) {
            return;
          }
          drag.current = {
            x: event.clientX,
            y: event.clientY,
            left: position.x,
            top: position.y
          };
          event.currentTarget.setPointerCapture(event.pointerId);
          event.preventDefault();
        }}
        onPointerMove={(event) => {
          if (drag.current) {
            setPosition(
              boundedPosition(
                drag.current.left + event.clientX - drag.current.x,
                drag.current.top + event.clientY - drag.current.y
              )
            );
          }
        }}
        onPointerUp={() => {
          drag.current = null;
        }}
        onPointerCancel={() => {
          drag.current = null;
        }}
        onLostPointerCapture={() => {
          drag.current = null;
        }}
        onKeyDown={(event) => {
          const delta = event.shiftKey ? 40 : 10;
          const offsets: Record<string, [number, number]> = {
            ArrowLeft: [-delta, 0],
            ArrowRight: [delta, 0],
            ArrowUp: [0, -delta],
            ArrowDown: [0, delta]
          };
          const offset = offsets[event.key];
          if (offset) {
            event.preventDefault();
            setPosition((current) =>
              boundedPosition(current.x + offset[0], current.y + offset[1])
            );
          }
        }}
      >
        <DragIndicator fontSize="small" />
        <h3>{title}</h3>
      </div>
      <div className={styles.featureEditorBody}>{children}</div>
    </div>,
    container
  );
}

interface PanelResizerProps {
  label: string;
  width: number;
  min: number;
  max: number;
  direction: 1 | -1;
  onResize: (width: number) => void;
}

function PanelResizer({
  label,
  width,
  min,
  max,
  direction,
  onResize
}: PanelResizerProps) {
  const drag = useRef<{ startX: number; startWidth: number } | null>(null);
  const clampWidth = (value: number) => Math.max(min, Math.min(max, value));

  return (
    <div
      className={styles.panelResizer}
      role="separator"
      tabIndex={0}
      aria-label={label}
      aria-orientation="vertical"
      aria-valuemin={min}
      aria-valuemax={max}
      aria-valuenow={width}
      onPointerDown={(event) => {
        if (event.button !== 0) {
          return;
        }
        drag.current = {
          startX: event.clientX,
          startWidth:
            event.currentTarget.parentElement!.getBoundingClientRect().width
        };
        event.currentTarget.setPointerCapture(event.pointerId);
        event.preventDefault();
      }}
      onPointerMove={(event) => {
        if (drag.current) {
          onResize(
            clampWidth(
              drag.current.startWidth +
                direction * (event.clientX - drag.current.startX)
            )
          );
        }
      }}
      onPointerUp={() => {
        drag.current = null;
      }}
      onPointerCancel={() => {
        drag.current = null;
      }}
      onKeyDown={(event) => {
        if (event.key === "ArrowLeft" || event.key === "ArrowRight") {
          event.preventDefault();
          const currentWidth =
            event.currentTarget.parentElement!.getBoundingClientRect().width;
          onResize(
            clampWidth(
              currentWidth + direction * (event.key === "ArrowRight" ? 10 : -10)
            )
          );
        }
      }}
    />
  );
}

function useServerSession() {
  const state = useSyncExternalStore(
    serverSession.subscribe,
    serverSession.getSnapshot,
    serverSession.getSnapshot
  );

  useEffect(() => {
    serverSession.start();
    return () => serverSession.stop();
  }, []);

  return state;
}

function trajectoryPath(projectId: string, trajectoryId: string): string {
  return `/api/v1/projects/${encodeURIComponent(projectId)}/trajectories/${encodeURIComponent(trajectoryId)}`;
}

function projectPath(projectId: string): string {
  return `/api/v1/projects/${encodeURIComponent(projectId)}`;
}

function uniqueTrajectoryName(
  name: string,
  trajectories: TrajectoryDocument[]
): string {
  const names = new Set(trajectories.map((trajectory) => trajectory.name));
  let candidate = name;
  let suffix = 1;
  while (names.has(candidate)) {
    candidate = `${name}_copy${suffix}`;
    suffix += 1;
  }
  return candidate;
}

function poseExpression(x: number, y: number, heading: number): string {
  return `Pose2d(${x} m, ${y} m, ${heading} rad)`;
}

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === "object" && value !== null && !Array.isArray(value);
}

function isClipboardWaypoint(value: unknown): value is Omit<Waypoint, "uuid"> {
  if (!isRecord(value) || !isRecord(value.pose)) {
    return false;
  }
  const pose = value.pose;
  const poseValue = pose.val;
  if (!isRecord(poseValue)) {
    return false;
  }
  const translation = poseValue.translation;
  const rotation = poseValue.rotation;
  return (
    typeof pose.exp === "string" &&
    isRecord(translation) &&
    typeof translation.x === "number" &&
    Number.isFinite(translation.x) &&
    typeof translation.y === "number" &&
    Number.isFinite(translation.y) &&
    isRecord(rotation) &&
    typeof rotation.radians === "number" &&
    Number.isFinite(rotation.radians) &&
    typeof value.intervals === "number" &&
    Number.isSafeInteger(value.intervals) &&
    value.intervals >= 0 &&
    typeof value.split === "boolean" &&
    typeof value.fixTranslation === "boolean" &&
    typeof value.fixHeading === "boolean" &&
    typeof value.overrideIntervals === "boolean"
  );
}

function clipboardWaypoint(
  value: Record<string, unknown>
): Omit<Waypoint, "uuid"> | null {
  if (isClipboardWaypoint(value)) {
    return value;
  }
  function isScalarExpression(
    scalar: unknown
  ): scalar is { exp: string; val: number } {
    return (
      isRecord(scalar) &&
      typeof scalar.exp === "string" &&
      scalar.exp.trim().length > 0 &&
      typeof scalar.val === "number" &&
      Number.isFinite(scalar.val)
    );
  }
  if (
    !isScalarExpression(value.x) ||
    !isScalarExpression(value.y) ||
    !isScalarExpression(value.heading)
  ) {
    return null;
  }
  const waypoint = {
    ...value,
    pose: {
      exp: `Pose2d((${value.x.exp}), (${value.y.exp}), (${value.heading.exp}))`,
      val: {
        translation: { x: value.x.val, y: value.y.val },
        rotation: { radians: value.heading.val }
      }
    }
  };
  return isClipboardWaypoint(waypoint) ? waypoint : null;
}

function isTextEditingTarget(target: EventTarget | null): boolean {
  return (
    target instanceof HTMLElement &&
    (target.isContentEditable ||
      target.closest("input, textarea, select") !== null)
  );
}

function createDefaultProject(): ProjectDocument {
  const expression = <T,>(exp: string, val: T) => ({ exp, val });
  const modules = [
    [-0.3, 0.3],
    [0.3, 0.3],
    [0.3, -0.3],
    [-0.3, -0.3]
  ];
  const bumperVertices = [
    [-0.45, -0.45],
    [0.45, -0.45],
    [0.45, 0.45],
    [-0.45, 0.45]
  ];

  return {
    uuid: crypto.randomUUID(),
    name: "Untitled",
    version: 4,
    type: "Swerve",
    variables: { variables: {}, order: [] },
    config: {
      mass: expression("55 kg", 55),
      inertia: expression("5 kg*m^2", 5),
      gearing: expression("6.75", 6.75),
      radius: expression("0.05 m", 0.05),
      cof: expression("1.2", 1.2),
      wheels: {
        swerve: {
          modules: modules.map(([x, y]) =>
            expression(`Translation2d(${x} m, ${y} m)`, { x, y })
          )
        }
      },
      bumpers: expression(
        `[${bumperVertices.map(([x, y]) => `Translation2d(${x} m, ${y} m)`).join(", ")}]`,
        { vertices: bumperVertices.map(([x, y]) => ({ x, y })) }
      ),
      motor: {
        freeSpeed: expression("6000 RPM", 628.3185307179587),
        stallTorque: expression("2.6 N * m", 2.6),
        kT: expression("0.019 N * m / A", 0.019),
        kV: expression("0.019 V * s / rad", 0.019),
        supplyLimit: expression("60 A", 60),
        statorLimit: expression("80 A", 80)
      }
    },
    codegen: {
      root: "",
      genVars: true,
      genTrajData: true,
      useChoreoLib: true
    }
  };
}

function ServerWorkspace() {
  const state = useServerSession();
  useEffect(() => {
    if (isTauri() || !state.status?.dirty) {
      return;
    }
    const confirmBeforeUnload = (event: BeforeUnloadEvent) => {
      event.preventDefault();
      event.returnValue = "";
    };
    window.addEventListener("beforeunload", confirmBeforeUnload);
    return () =>
      window.removeEventListener("beforeunload", confirmBeforeUnload);
  }, [state.status?.dirty]);
  const [selectedTrajectoryId, setSelectedTrajectoryId] = useState("");
  const [selectedWaypointId, setSelectedWaypointId] = useState("");
  const [selectedConstraintId, setSelectedConstraintId] = useState("");
  const [selectedEventMarkerId, setSelectedEventMarkerId] = useState("");
  const [activeEditor, setActiveEditor] = useState<
    "waypoint" | "constraint" | "marker" | "none"
  >("waypoint");
  const [pending, setPending] = useState(false);
  const [mainMenuOpen, setMainMenuOpen] = useState(false);
  const [settingsOpen, setSettingsOpen] = useState(false);
  const [settingsRevision, setSettingsRevision] = useState<number | null>(null);
  const [projectNameDraft, setProjectNameDraft] = useState("");
  const [driveTypeDraft, setDriveTypeDraft] =
    useState<ProjectDocument["type"]>("Swerve");
  const [robotConfigDraft, setRobotConfigDraft] =
    useState<ServerRobotConfig | null>(null);
  const [codeGenDraft, setCodeGenDraft] = useState<ServerCodeGenConfig>({});
  const [variablesOpen, setVariablesOpen] = useState(true);
  const [featureWidth, setFeatureWidth] = useState(300);
  const [variablesWidth, setVariablesWidth] = useState(460);
  const [floatingArea, setFloatingArea] = useState<HTMLDivElement | null>(null);
  const [renamingTrajectoryId, setRenamingTrajectoryId] = useState("");
  const [pathConfigId, setPathConfigId] = useState("");
  const [tabMenu, setTabMenu] = useState<{
    anchor: HTMLElement;
    trajectory: TrajectoryDocument;
  } | null>(null);
  const [animationTimestamp, setAnimationTimestamp] = useState(0);
  const [placementType, setPlacementType] = useState<ServerWaypointType | null>(
    SERVER_WAYPOINT_TYPE_DEFAULT
  );
  const [constraintTool, setConstraintTool] =
    useState<ServerConstraintType | null>(null);
  const [markerTool, setMarkerTool] = useState(false);
  const [visibleLayers, setVisibleLayers] = useState(
    SERVER_VIEW_LAYER_DEFAULTS
  );
  const [pathGradient, setPathGradient] = useState<ServerPathGradient>(() => {
    let saved: string | null;
    try {
      saved = localStorage.getItem(LocalStorageKeys.PATH_GRADIENT);
    } catch (error) {
      console.warn("Could not load the path gradient preference", error);
      return "LinearVelocity";
    }
    if (saved === null) {
      return "LinearVelocity";
    }
    const option = Object.values(PathGradients).find(
      (gradient) => gradient.name === saved
    );
    if (!option) {
      console.warn(`Unknown saved path gradient: ${saved}`);
      return "LinearVelocity";
    }
    return option.name;
  });
  const [focusRanges, setFocusRanges] = useState<
    Record<string, { start: number; end: number; count: number }>
  >({});
  const [actionError, setActionError] = useState<string | null>(null);
  const [codeGenError, setCodeGenError] = useState<string | null>(null);
  const [codeGenRetry, setCodeGenRetry] = useState(0);
  const [actionMessage, setActionMessage] = useState<string | null>(null);
  const defaultProjectRequested = useRef(false);
  const snapshot = state.snapshot;
  const project = snapshot?.project;
  const trajectories = snapshot?.trajectories ?? [];

  useEffect(() => {
    const status = state.status;
    if (!snapshot) {
      javaCodegen.clear();
      setCodeGenError(null);
      return;
    }
    if (
      !status ||
      status.projectId !== snapshot.project.uuid ||
      status.revision !== snapshot.revision ||
      status.persistenceBlocked ||
      !status.projectDirectory
    ) {
      javaCodegen.clear();
      return;
    }
    let active = true;
    javaCodegen.schedule(status.projectDirectory, snapshot, (error) => {
      if (active) {
        setCodeGenError(error);
      }
    });
    return () => {
      active = false;
    };
  }, [
    snapshot,
    state.status?.projectId,
    state.status?.projectDirectory,
    state.status?.revision,
    state.status?.persistenceBlocked,
    codeGenRetry
  ]);

  useEffect(() => {
    if (
      !state.connected ||
      !state.status ||
      state.status.open ||
      defaultProjectRequested.current
    ) {
      return;
    }
    defaultProjectRequested.current = true;
    setPending(true);
    setActionError(null);
    serverSession.clearError();
    setActionMessage("Creating project");
    void serverSession
      .createNewProject(createDefaultProject())
      .catch((error: unknown) => {
        setActionError(error instanceof Error ? error.message : String(error));
        setActionMessage(null);
      })
      .finally(() => setPending(false));
  }, [state.connected, state.status]);

  useEffect(() => {
    if (
      !trajectories.some(
        (trajectory) => trajectory.uuid === selectedTrajectoryId
      )
    ) {
      setSelectedTrajectoryId(trajectories[0]?.uuid ?? "");
    }
  }, [selectedTrajectoryId, trajectories]);

  const activeTrajectory = trajectories.find(
    (trajectory) => trajectory.uuid === selectedTrajectoryId
  );
  const pathConfigTrajectory = trajectories.find(
    (trajectory) => trajectory.uuid === pathConfigId
  );
  const waypointCount = activeTrajectory?.params.waypoints.length ?? 0;
  const lastWaypointIndex = Math.max(0, waypointCount - 1);
  const savedFocusRange = focusRanges[selectedTrajectoryId];
  const focusEnd =
    !savedFocusRange || savedFocusRange.end === savedFocusRange.count - 1
      ? lastWaypointIndex
      : Math.min(savedFocusRange.end, lastWaypointIndex);
  const focusStart = Math.min(savedFocusRange?.start ?? 0, focusEnd);
  const focusRange: [number, number] = [focusStart, focusEnd];

  useEffect(() => {
    if (!selectedTrajectoryId) {
      return;
    }
    setFocusRanges((ranges) => {
      const current = ranges[selectedTrajectoryId];
      if (
        current?.start === focusStart &&
        current.end === focusEnd &&
        current.count === waypointCount
      ) {
        return ranges;
      }
      return {
        ...ranges,
        [selectedTrajectoryId]: {
          start: focusStart,
          end: focusEnd,
          count: waypointCount
        }
      };
    });
  }, [selectedTrajectoryId, focusStart, focusEnd, waypointCount]);
  const activeGeneration = state.status?.generations.find(
    (generation) => generation.trajectoryId === activeTrajectory?.uuid
  );
  const generationActive = Boolean(activeGeneration);
  const trajectoryLocked =
    activeGeneration?.status === "running" ||
    activeGeneration?.status === "cancelling";
  function isTrajectoryLocked(id: string) {
    return state.status?.generations.some(
      (generation) =>
        generation.trajectoryId === id &&
        (generation.status === "running" || generation.status === "cancelling")
    );
  }
  const selectedWaypoint = activeTrajectory?.params.waypoints.find(
    (waypoint) => waypoint.uuid === selectedWaypointId
  );
  const selectedConstraint = activeTrajectory?.params.constraints.find(
    (constraint) => constraint.uuid === selectedConstraintId
  );
  const selectedEventMarker = activeTrajectory?.events.find(
    (marker) => marker.uuid === selectedEventMarkerId
  );

  const bumperVertices =
    (
      project?.config as
        | { bumpers?: { val?: { vertices?: { x: number; y: number }[] } } }
        | undefined
    )?.bumpers?.val?.vertices ?? [];
  const outputSamples = activeTrajectory?.output?.trajectory?.samples ?? [];
  const previewSamples = activeGeneration?.progress?.samples;
  const displayedSamples = previewSamples ?? outputSamples;
  const gradientUnavailable =
    pathGradient === "LinearVelocity" &&
    displayedSamples.length > 1 &&
    project !== undefined &&
    [
      project.config.motor.freeSpeed.val,
      project.config.gearing.val,
      project.config.radius.val
    ].some((value) => !Number.isFinite(value) || value <= 0);
  const fieldSamples = outputSamples.map((sample) => ({
    t: sample.time,
    ...sample.pose.translation,
    heading: sample.pose.rotation.radians
  }));
  const animatedPose = sample(animationTimestamp, fieldSamples);
  const timedMarkers = (activeTrajectory?.events ?? []).flatMap((marker) => {
    if (marker.from.targetTime === null) {
      return [];
    }
    return [
      {
        uuid: marker.uuid,
        name: marker.name,
        time: marker.from.targetTime + marker.from.offset.val
      }
    ];
  });
  const fieldMarkers = timedMarkers.flatMap((marker) => {
    const pose = sample(marker.time, fieldSamples);
    return pose ? [{ uuid: marker.uuid, ...pose }] : [];
  });

  useEffect(() => {
    setAnimationTimestamp(0);
  }, [selectedTrajectoryId]);

  useEffect(() => {
    if (!project || !state.connected) {
      return;
    }
    let active = true;
    void serverSession
      .selectTrajectory(project.uuid, activeTrajectory?.uuid ?? null)
      .catch((error: unknown) => {
        if (active) {
          setActionError(
            error instanceof Error ? error.message : String(error)
          );
        }
      });
    return () => {
      active = false;
    };
  }, [project?.uuid, activeTrajectory?.uuid, state.connected]);

  useEffect(() => {
    if (
      selectedWaypointId &&
      !activeTrajectory?.params.waypoints.some(
        (waypoint) => waypoint.uuid === selectedWaypointId
      )
    ) {
      setSelectedWaypointId("");
    }
  }, [activeTrajectory, selectedWaypointId]);

  useEffect(() => {
    if (
      !activeTrajectory?.params.constraints.some(
        (constraint) => constraint.uuid === selectedConstraintId
      )
    ) {
      setSelectedConstraintId("");
    }
    if (
      !activeTrajectory?.events.some(
        (marker) => marker.uuid === selectedEventMarkerId
      )
    ) {
      setSelectedEventMarkerId("");
    }
  }, [activeTrajectory, selectedConstraintId, selectedEventMarkerId]);

  function toggleLayer(layer: keyof ServerViewLayers) {
    setVisibleLayers((current) => ({ ...current, [layer]: !current[layer] }));
  }

  function changePathGradient(gradient: ServerPathGradient) {
    setPathGradient(gradient);
    try {
      localStorage.setItem(LocalStorageKeys.PATH_GRADIENT, gradient);
    } catch (error) {
      setActionError(
        `Could not save the path gradient preference: ${error instanceof Error ? error.message : String(error)}`
      );
    }
  }

  async function perform(action: () => Promise<unknown>, message: string) {
    if (pending) {
      return false;
    }
    setPending(true);
    setActionError(null);
    serverSession.clearError();
    setActionMessage(message);
    try {
      await action();
      return true;
    } catch (error) {
      setActionError(error instanceof Error ? error.message : String(error));
      setActionMessage(null);
      return false;
    } finally {
      setPending(false);
    }
  }

  async function addTrajectory() {
    if (!project || pending) {
      return;
    }
    const uuid = crypto.randomUUID();
    const path = `/api/v1/projects/${encodeURIComponent(project.uuid)}/trajectories`;
    await perform(async () => {
      await serverSession.mutate(path, "POST", {
        uuid,
        name: uniqueTrajectoryName("NewPath", trajectories),
        version: TRAJECTORY_SCHEMA_VERSION,
        config: null,
        snapshot: null,
        params: {
          waypoints: [],
          constraints: [],
          targetDt: { exp: "0.05 s", val: 0.05 }
        },
        output: null,
        events: []
      });
      setSelectedTrajectoryId(uuid);
    }, "Adding trajectory");
  }

  async function generateTrajectories(targets: TrajectoryDocument[]) {
    if (!project || targets.length === 0) {
      return;
    }
    await perform(
      async () => {
        for (const trajectory of targets) {
          await serverSession.mutate(
            `${trajectoryPath(project.uuid, trajectory.uuid)}/generations`,
            "POST",
            {}
          );
        }
      },
      targets.length === 1 ? "Generating trajectory" : "Generating trajectories"
    );
  }

  function generateAll() {
    void generateTrajectories(trajectories);
  }

  function generateAllOutdated() {
    const outdated = trajectories.filter(
      (trajectory) =>
        trajectory.output === null ||
        JSON.stringify(trajectory.snapshot) !==
          JSON.stringify(trajectory.params)
    );
    void generateTrajectories(outdated);
  }

  async function duplicateTrajectory(trajectory: TrajectoryDocument) {
    if (!project) {
      return;
    }
    const uuid = crypto.randomUUID();
    const waypointIds = new Map(
      trajectory.params.waypoints.map((waypoint) => [
        waypoint.uuid,
        crypto.randomUUID()
      ])
    );
    const remapWaypointId = (
      id: { uuid: string } | "first" | "last"
    ): { uuid: string } | "first" | "last" =>
      typeof id === "string"
        ? id
        : { uuid: waypointIds.get(id.uuid) ?? id.uuid };
    const duplicate: TrajectoryDocument = {
      ...trajectory,
      uuid,
      name: uniqueTrajectoryName(trajectory.name, trajectories),
      config: null,
      snapshot: null,
      output: null,
      params: {
        ...trajectory.params,
        waypoints: trajectory.params.waypoints.map((waypoint) => ({
          ...waypoint,
          uuid: waypointIds.get(waypoint.uuid)!,
          pose: { ...waypoint.pose }
        })),
        constraints: trajectory.params.constraints.map((constraint) => ({
          ...constraint,
          uuid: crypto.randomUUID(),
          from: remapWaypointId(constraint.from),
          ...(constraint.to ? { to: remapWaypointId(constraint.to) } : {})
        }))
      },
      events: trajectory.events.map((marker) => ({
        ...marker,
        uuid: crypto.randomUUID(),
        from: { ...marker.from, target: remapWaypointId(marker.from.target) }
      }))
    };
    await perform(async () => {
      await serverSession.mutate(
        `/api/v1/projects/${encodeURIComponent(project.uuid)}/trajectories`,
        "POST",
        duplicate
      );
    }, "Duplicating trajectory");
  }

  async function addWaypoint(
    x: number,
    y: number,
    heading = 0,
    type = placementType
  ) {
    if (
      !project ||
      !activeTrajectory ||
      !state.connected ||
      pending ||
      trajectoryLocked ||
      !type
    ) {
      return;
    }
    const waypoint: Waypoint = {
      uuid: crypto.randomUUID(),
      pose: {
        exp: poseExpression(x, y, heading),
        val: { translation: { x, y }, rotation: { radians: heading } }
      },
      intervals: 20,
      split: false,
      fixTranslation: type === "full" || type === "translation",
      fixHeading: type === "full" || type === "heading",
      overrideIntervals: false
    };
    const added = await perform(
      () =>
        serverSession.mutate(
          `${trajectoryPath(project.uuid, activeTrajectory.uuid)}/waypoints`,
          "POST",
          waypoint
        ),
      "Adding waypoint"
    );
    if (added) {
      setSelectedWaypointId(waypoint.uuid);
      setActiveEditor("waypoint");
    }
  }

  async function patchWaypoint(waypoint: Waypoint, pose: Waypoint["pose"]) {
    if (!project || !activeTrajectory) {
      return false;
    }
    return perform(
      () =>
        serverSession.mutate(
          `${trajectoryPath(project.uuid, activeTrajectory.uuid)}/waypoints/${encodeURIComponent(waypoint.uuid)}`,
          "PATCH",
          { pose },
          "application/merge-patch+json"
        ),
      "Updating waypoint"
    );
  }

  async function createPoseVariable(waypoint: Waypoint, name: string) {
    if (!project || !activeTrajectory) {
      return;
    }
    await perform(async () => {
      const current = serverSession.getSnapshot().snapshot;
      const currentWaypoint = current?.trajectories
        .find((trajectory) => trajectory.uuid === activeTrajectory.uuid)
        ?.params.waypoints.find((item) => item.uuid === waypoint.uuid);
      if (
        !current ||
        current.project.uuid !== project.uuid ||
        currentWaypoint?.pose.exp !== waypoint.pose.exp
      ) {
        throw new Error(
          "The waypoint changed. Reopen its editor before creating a pose variable."
        );
      }
      if (
        Object.values(current.project.variables.variables).some(
          (variable) => variable.namespacePath === "" && variable.name === name
        )
      ) {
        throw new Error("A variable with that name already exists.");
      }
      const id = crypto.randomUUID();
      await serverSession.mutate(
        projectPath(project.uuid),
        "PATCH",
        {
          variables: {
            variables: {
              [id]: {
                name,
                namespacePath: "",
                expression: waypoint.pose.exp,
                type: "Pose2d",
                value: waypoint.pose.val
              }
            },
            order: [...current.project.variables.order, id]
          }
        },
        "application/merge-patch+json",
        current.revision
      );
      try {
        const updated = serverSession.getSnapshot().snapshot;
        const updatedWaypoint = updated?.trajectories
          .find((trajectory) => trajectory.uuid === activeTrajectory.uuid)
          ?.params.waypoints.find((item) => item.uuid === waypoint.uuid);
        if (
          !updated ||
          updated.project.uuid !== project.uuid ||
          !updated.project.variables.variables[id] ||
          updatedWaypoint?.pose.exp !== waypoint.pose.exp
        ) {
          throw new Error("The project or waypoint changed.");
        }
        await serverSession.mutate(
          `${trajectoryPath(project.uuid, activeTrajectory.uuid)}/waypoints/${encodeURIComponent(waypoint.uuid)}`,
          "PATCH",
          { pose: { ...updatedWaypoint.pose, exp: name } },
          "application/merge-patch+json",
          updated.revision
        );
      } catch (error) {
        throw new Error(
          `Created pose variable "${name}", but could not assign it: ${error instanceof Error ? error.message : String(error)}`
        );
      }
    }, "Creating pose variable");
  }

  async function dragWaypoint(
    waypointId: string,
    expression: string,
    originalExpression: string
  ) {
    const waypoint = activeTrajectory?.params.waypoints.find(
      (entry) => entry.uuid === waypointId
    );
    if (!waypoint || waypoint.pose.exp !== originalExpression) {
      return;
    }
    await patchWaypoint(waypoint, { ...waypoint.pose, exp: expression });
  }

  async function patchWaypointOptions(
    waypoint: Waypoint,
    options: Partial<
      Pick<
        Waypoint,
        | "intervals"
        | "split"
        | "fixTranslation"
        | "fixHeading"
        | "overrideIntervals"
      >
    >
  ) {
    if (!project || !activeTrajectory) {
      return;
    }
    await perform(
      () =>
        serverSession.mutate(
          `${trajectoryPath(project.uuid, activeTrajectory.uuid)}/waypoints/${encodeURIComponent(waypoint.uuid)}`,
          "PATCH",
          options,
          "application/merge-patch+json"
        ),
      "Updating waypoint"
    );
  }

  async function deleteWaypoint(waypoint: Waypoint, index: number) {
    if (
      !project ||
      !activeTrajectory ||
      !window.confirm(`Delete waypoint ${index + 1}?`)
    ) {
      return;
    }
    await perform(
      () =>
        serverSession.mutate(
          `${trajectoryPath(project.uuid, activeTrajectory.uuid)}/waypoints/${encodeURIComponent(waypoint.uuid)}`,
          "DELETE"
        ),
      "Deleting waypoint"
    );
  }

  async function addConstraint(
    type: ServerConstraintType,
    startIndex?: number,
    endIndex?: number
  ) {
    if (!project || !activeTrajectory) {
      return;
    }
    const waypoints = activeTrajectory.params.waypoints;
    const fromIndex = startIndex ?? waypoints.length - 1;
    const fromWaypoint = waypoints[fromIndex];
    const toWaypoint = endIndex === undefined ? undefined : waypoints[endIndex];
    if (!fromWaypoint) {
      return;
    }
    const position = fromWaypoint.pose.val.translation;
    const data =
      type === "StopPoint"
        ? { type }
        : type === "PointAt"
          ? {
              type,
              x: { exp: "0 m", val: 0 },
              y: { exp: "0 m", val: 0 },
              tolerance: { exp: "1 deg", val: Math.PI / 180 },
              flip: false
            }
          : type === "MaxLinearVelocity"
            ? { type, max: { exp: "2 m / s", val: 2 } }
            : type === "MaxLinearAcceleration"
              ? { type, max: { exp: "10 m / s^2", val: 10 } }
              : type === "MaxAngularVelocity"
                ? { type, max: { exp: "2 rad / s", val: 2 } }
                : type === "Heading"
                  ? {
                      type,
                      heading: {
                        exp: "Rotation2d(0 rad)",
                        val: { radians: 0 }
                      },
                      tolerance: { exp: "10 deg", val: Math.PI / 18 }
                    }
                  : {
                      type,
                      circle: {
                        exp: `Ellipse2d(Pose2d(${position.x} m, ${position.y} m, 0 rad), 1 m, 1 m)`,
                        val: {
                          center: {
                            translation: position,
                            rotation: { radians: 0 }
                          },
                          xSemiAxis: 1,
                          ySemiAxis: 1
                        }
                      }
                    };
    const constraint: ConstraintDocument = {
      uuid: crypto.randomUUID(),
      from: { uuid: fromWaypoint.uuid },
      ...(type !== "StopPoint" && toWaypoint
        ? { to: { uuid: toWaypoint.uuid } }
        : {}),
      data,
      enabled: true
    };
    await perform(
      () =>
        serverSession.mutate(
          `${trajectoryPath(project.uuid, activeTrajectory.uuid)}/constraints`,
          "POST",
          constraint
        ),
      "Adding constraint"
    );
    setSelectedConstraintId(constraint.uuid);
    setActiveEditor("constraint");
    setConstraintTool(null);
  }

  async function toggleConstraint(constraintId: string, enabled: boolean) {
    if (!project || !activeTrajectory) {
      return;
    }
    await perform(
      () =>
        serverSession.mutate(
          `${trajectoryPath(project.uuid, activeTrajectory.uuid)}/constraints/${encodeURIComponent(constraintId)}`,
          "PATCH",
          { enabled },
          "application/merge-patch+json"
        ),
      enabled ? "Enabling constraint" : "Disabling constraint"
    );
  }

  async function deleteConstraint(constraintId: string) {
    if (!project || !activeTrajectory) {
      return;
    }
    await perform(
      () =>
        serverSession.mutate(
          `${trajectoryPath(project.uuid, activeTrajectory.uuid)}/constraints/${encodeURIComponent(constraintId)}`,
          "DELETE"
        ),
      "Deleting constraint"
    );
  }

  async function patchConstraint(
    constraint: ConstraintDocument,
    data: ConstraintDocument["data"]
  ) {
    if (!project || !activeTrajectory) {
      return false;
    }
    return perform(
      () =>
        serverSession.mutate(
          `${trajectoryPath(project.uuid, activeTrajectory.uuid)}/constraints/${encodeURIComponent(constraint.uuid)}`,
          "PATCH",
          { data },
          "application/merge-patch+json"
        ),
      "Updating constraint"
    );
  }

  async function patchConstraintScope(
    constraint: ConstraintDocument,
    from: ConstraintDocument["from"],
    to: NonNullable<ConstraintDocument["to"]> | null
  ) {
    if (!project || !activeTrajectory) {
      return;
    }
    await perform(
      () =>
        serverSession.mutate(
          `${trajectoryPath(project.uuid, activeTrajectory.uuid)}/constraints/${encodeURIComponent(constraint.uuid)}`,
          "PATCH",
          { from, to },
          "application/merge-patch+json"
        ),
      "Updating constraint scope"
    );
  }

  async function addEventMarker(waypointId?: string) {
    if (!project || !activeTrajectory) {
      return;
    }
    const waypoint = waypointId
      ? activeTrajectory.params.waypoints.find(
          (point) => point.uuid === waypointId
        )
      : activeTrajectory.params.waypoints.at(-1);
    if (!waypoint) {
      return;
    }
    const generatedWaypointIndex =
      activeTrajectory.snapshot?.waypoints.findIndex(
        (point) => point.uuid === waypoint.uuid
      ) ?? -1;
    const targetTime =
      generatedWaypointIndex >= 0
        ? (activeTrajectory.output?.waypoints?.[generatedWaypointIndex] ?? null)
        : null;
    const markerId = crypto.randomUUID();
    const added = await perform(
      () =>
        serverSession.mutate(
          `${trajectoryPath(project.uuid, activeTrajectory.uuid)}/event-markers`,
          "POST",
          {
            uuid: markerId,
            name: `Marker ${activeTrajectory.events.length + 1}`,
            from: {
              target: { uuid: waypoint.uuid },
              targetTime,
              offset: { exp: "0 s", val: 0 }
            }
          }
        ),
      "Adding event marker"
    );
    if (added) {
      setSelectedEventMarkerId(markerId);
      setMarkerTool(false);
      setConstraintTool(null);
      setActiveEditor("marker");
    }
  }

  async function deleteEventMarker(markerId: string) {
    if (!project || !activeTrajectory) {
      return;
    }
    await perform(
      () =>
        serverSession.mutate(
          `${trajectoryPath(project.uuid, activeTrajectory.uuid)}/event-markers/${encodeURIComponent(markerId)}`,
          "DELETE"
        ),
      "Deleting event marker"
    );
  }

  async function patchEventMarker(
    marker: EventMarkerDocument,
    patch: EventMarkerEdit
  ) {
    if (!project || !activeTrajectory || !snapshot) {
      return false;
    }
    if ("event" in patch) {
      // Replacing the array avoids recursively merging incompatible command data.
      return perform(
        () =>
          serverSession.mutate(
            trajectoryPath(project.uuid, activeTrajectory.uuid),
            "PATCH",
            {
              events: activeTrajectory.events.map((item) =>
                item.uuid === marker.uuid
                  ? {
                      ...item,
                      ...patch,
                      from: { ...item.from, ...patch.from }
                    }
                  : item
              )
            },
            "application/merge-patch+json",
            snapshot.revision
          ),
        "Updating event marker command"
      );
    }
    return perform(
      () =>
        serverSession.mutate(
          `${trajectoryPath(project.uuid, activeTrajectory.uuid)}/event-markers/${encodeURIComponent(marker.uuid)}`,
          "PATCH",
          patch,
          "application/merge-patch+json"
        ),
      "Updating event marker"
    );
  }

  async function reorderWaypoints(source: number, destination: number) {
    if (!project || !activeTrajectory || !snapshot) {
      return;
    }
    const waypoints = [...activeTrajectory.params.waypoints];
    if (
      source < 0 ||
      destination < 0 ||
      source >= waypoints.length ||
      destination >= waypoints.length ||
      source === destination
    ) {
      return;
    }
    const [waypoint] = waypoints.splice(source, 1);
    waypoints.splice(destination, 0, waypoint);
    await perform(
      () =>
        serverSession.mutate(
          trajectoryPath(project.uuid, activeTrajectory.uuid),
          "PATCH",
          { params: { waypoints } },
          "application/merge-patch+json",
          snapshot.revision
        ),
      "Reordering waypoints"
    );
  }

  async function renameTrajectory(
    trajectory: TrajectoryDocument,
    name: string
  ) {
    const trimmed = name.trim();
    if (!project || trimmed === trajectory.name) {
      return;
    }
    const issue = isValidIdentifier(trimmed);
    if (issue) {
      setActionError(`Invalid trajectory name: ${issue.uiMessage}`);
      return;
    }
    if (
      trajectories.some(
        (other) => other.uuid !== trajectory.uuid && other.name === trimmed
      )
    ) {
      setActionError("A trajectory with that name already exists.");
      return;
    }
    await perform(
      () =>
        serverSession.mutate(
          trajectoryPath(project.uuid, trajectory.uuid),
          "PATCH",
          { name: trimmed },
          "application/merge-patch+json"
        ),
      "Renaming trajectory"
    );
  }

  async function patchVariable(
    id: string,
    patch: { name?: string; expression?: string }
  ) {
    if (!project) {
      return false;
    }
    return perform(
      () =>
        serverSession.mutate(
          `${projectPath(project.uuid)}/variables/${encodeURIComponent(id)}`,
          "PATCH",
          patch,
          "application/merge-patch+json"
        ),
      "Updating variable"
    );
  }

  async function addVariable(variable: ServerVariable) {
    if (!project) {
      return;
    }
    const id = crypto.randomUUID();
    const order =
      project.variables.order ??
      Object.keys(project.variables.variables).sort();
    await perform(
      () =>
        serverSession.mutate(
          projectPath(project.uuid),
          "PATCH",
          {
            variables: {
              variables: { [id]: variable },
              order: [...order, id]
            }
          },
          "application/merge-patch+json"
        ),
      "Adding variable"
    );
  }

  async function deleteVariable(id: string) {
    if (!project) {
      return;
    }
    const order = (
      project.variables.order ?? Object.keys(project.variables.variables)
    ).filter((variableId) => variableId !== id);
    await perform(
      () =>
        serverSession.mutate(
          projectPath(project.uuid),
          "PATCH",
          { variables: { variables: { [id]: null }, order } },
          "application/merge-patch+json"
        ),
      "Deleting variable"
    );
  }

  async function reorderVariables(order: string[]) {
    if (!project) {
      return;
    }
    await perform(
      () =>
        serverSession.mutate(
          projectPath(project.uuid),
          "PATCH",
          { variables: { order } },
          "application/merge-patch+json"
        ),
      "Reordering variables"
    );
  }

  async function deleteTrajectory(trajectory: TrajectoryDocument) {
    if (!project || !window.confirm(`Delete ${trajectory.name}?`)) {
      return;
    }
    await perform(
      () =>
        serverSession.mutate(
          trajectoryPath(project.uuid, trajectory.uuid),
          "DELETE"
        ),
      "Deleting trajectory"
    );
  }

  async function generateTrajectory(trajectory: TrajectoryDocument) {
    if (!project) {
      return;
    }
    await perform(async () => {
      await serverSession.mutate<{ operationId: string }>(
        `${trajectoryPath(project.uuid, trajectory.uuid)}/generations`,
        "POST",
        {}
      );
    }, "Starting generation");
  }

  async function cancelGeneration() {
    if (!project || !activeTrajectory || !activeGeneration) {
      return;
    }
    await perform(
      () =>
        serverSession.cancelGeneration(
          project.uuid,
          activeTrajectory.uuid,
          activeGeneration.operationId
        ),
      "Cancelling generation"
    );
  }

  function selectWaypointTool(type: ServerWaypointType | null) {
    if (!state.connected || pending || trajectoryLocked) {
      return;
    }
    setPlacementType(type);
    setConstraintTool(null);
    setMarkerTool(false);
    setActiveEditor(type ? "waypoint" : "none");
  }

  useEffect(() => {
    const bindings: { key: string; handler: KeyHandler }[] = [];
    function bind(key: string, handler: KeyHandler) {
      hotkeys(key, handler);
      bindings.push({ key, handler });
    }
    bind("escape", (event) => {
      event.preventDefault();
      setSelectedWaypointId("");
      setSelectedConstraintId("");
      setSelectedEventMarkerId("");
      setConstraintTool(null);
      setMarkerTool(false);
      setPlacementType(null);
      setActiveEditor("none");
    });
    bind("ctrl+o,command+o", (event) => {
      event.preventDefault();
      void openProject();
    });
    bind("ctrl+n,command+n", (event) => {
      event.preventDefault();
      void createProject();
    });
    bind("ctrl+z,command+z", (event) => {
      event.preventDefault();
      void perform(() => serverSession.undo(), "Undoing");
    });
    bind("ctrl+shift+z,command+shift+z,ctrl+y", (event) => {
      event.preventDefault();
      void perform(() => serverSession.redo(), "Redoing");
    });
    bind("g,ctrl+g,command+g", (event) => {
      event.preventDefault();
      if (activeTrajectory && !generationActive) {
        void generateTrajectory(activeTrajectory);
      }
    });
    bind("1", () => selectWaypointTool("full"));
    bind("2", () => selectWaypointTool("translation"));
    bind("3", () => selectWaypointTool("heading"));
    bind("4", () => selectWaypointTool("empty"));
    bind("shift+1", () => {
      if (selectedWaypoint && !trajectoryLocked) {
        void patchWaypointOptions(selectedWaypoint, {
          fixTranslation: true,
          fixHeading: true
        });
      }
    });
    bind("shift+2", () => {
      if (selectedWaypoint && !trajectoryLocked) {
        void patchWaypointOptions(selectedWaypoint, {
          fixTranslation: true,
          fixHeading: false
        });
      }
    });
    bind("shift+3", () => {
      if (selectedWaypoint && !trajectoryLocked) {
        void patchWaypointOptions(selectedWaypoint, {
          fixTranslation: false,
          fixHeading: true
        });
      }
    });
    bind("shift+4", () => {
      if (selectedWaypoint && !trajectoryLocked) {
        void patchWaypointOptions(selectedWaypoint, {
          fixTranslation: false,
          fixHeading: false
        });
      }
    });
    bind("left,z", () => {
      const waypoints = activeTrajectory?.params.waypoints ?? [];
      if (waypoints.length === 0) {
        return;
      }
      const index = waypoints.findIndex(
        (waypoint) => waypoint.uuid === selectedWaypointId
      );
      setSelectedWaypointId(waypoints[Math.max(0, index - 1)].uuid);
      setActiveEditor("waypoint");
    });
    bind("right,x", () => {
      const waypoints = activeTrajectory?.params.waypoints ?? [];
      if (waypoints.length === 0) {
        return;
      }
      const index = waypoints.findIndex(
        (waypoint) => waypoint.uuid === selectedWaypointId
      );
      setSelectedWaypointId(
        waypoints[Math.min(waypoints.length - 1, Math.max(0, index) + 1)].uuid
      );
      setActiveEditor("waypoint");
    });
    bind("f", () => {
      const pose =
        activeEditor === "waypoint" ? selectedWaypoint?.pose.val : undefined;
      void addWaypoint(
        pose?.translation.x ?? 5,
        pose?.translation.y ?? 5,
        pose?.rotation.radians ?? 0,
        "full"
      );
    });
    bind("delete,backspace", () => {
      if (selectedWaypoint && activeTrajectory && !trajectoryLocked) {
        void deleteWaypoint(
          selectedWaypoint,
          activeTrajectory.params.waypoints.indexOf(selectedWaypoint)
        );
      }
    });
    bind(
      "w,a,s,d,q,e,shift+w,shift+a,shift+s,shift+d,shift+q,shift+e",
      (event) => {
        if (!selectedWaypoint || trajectoryLocked) {
          return;
        }
        const literal = literalWaypointComponents(selectedWaypoint.pose.exp);
        if (!literal) {
          return;
        }
        const step = event.shiftKey ? 0.5 : 0.1;
        let exp = selectedWaypoint.pose.exp;
        if (event.key.toLowerCase() === "w") {
          exp =
            replaceLiteralWaypointComponent(exp, "y", literal.y + step) ?? exp;
        } else if (event.key.toLowerCase() === "s") {
          exp =
            replaceLiteralWaypointComponent(exp, "y", literal.y - step) ?? exp;
        } else if (event.key.toLowerCase() === "d") {
          exp =
            replaceLiteralWaypointComponent(exp, "x", literal.x + step) ?? exp;
        } else if (event.key.toLowerCase() === "a") {
          exp =
            replaceLiteralWaypointComponent(exp, "x", literal.x - step) ?? exp;
        } else if (event.key.toLowerCase() === "q") {
          const rotation =
            literal.heading + (event.shiftKey ? Math.PI / 4 : Math.PI / 16);
          exp =
            replaceLiteralWaypointComponent(exp, "heading", rotation) ?? exp;
        } else if (event.key.toLowerCase() === "e") {
          const rotation =
            literal.heading - (event.shiftKey ? Math.PI / 4 : Math.PI / 16);
          exp =
            replaceLiteralWaypointComponent(exp, "heading", rotation) ?? exp;
        }
        if (exp !== selectedWaypoint.pose.exp) {
          void patchWaypoint(selectedWaypoint, {
            ...selectedWaypoint.pose,
            exp
          });
        }
      }
    );
    return () => {
      for (const { key, handler } of bindings) {
        hotkeys.unbind(key, "all", handler);
      }
    };
  }, [
    activeEditor,
    activeTrajectory,
    generationActive,
    pending,
    selectedWaypoint,
    selectedWaypointId,
    state.connected,
    trajectoryLocked
  ]);

  useEffect(() => {
    function copyWaypoint(event: ClipboardEvent) {
      if (
        isTextEditingTarget(event.target) ||
        window.getSelection()?.toString() ||
        !selectedWaypoint ||
        activeEditor !== "waypoint" ||
        !event.clipboardData
      ) {
        return;
      }
      const { uuid: _uuid, ...waypoint } = selectedWaypoint;
      event.clipboardData.setData(
        "text/plain",
        JSON.stringify({ dataType: "choreo/waypoint", ...waypoint })
      );
      event.preventDefault();
    }

    function pasteWaypoint(event: ClipboardEvent) {
      if (isTextEditingTarget(event.target) || !event.clipboardData) {
        return;
      }
      let value: unknown;
      try {
        value = JSON.parse(event.clipboardData.getData("text/plain"));
      } catch {
        return;
      }
      if (!isRecord(value) || value.dataType !== "choreo/waypoint") {
        return;
      }
      event.preventDefault();
      const copiedWaypoint = clipboardWaypoint(value);
      if (!copiedWaypoint) {
        setActionError("Clipboard waypoint is invalid.");
        return;
      }
      if (!project || !activeTrajectory || !snapshot || !state.connected) {
        setActionError("Open a project before pasting a waypoint.");
        return;
      }
      if (pending || trajectoryLocked) {
        setActionError("The trajectory cannot be edited right now.");
        return;
      }
      const waypoint: Waypoint = {
        uuid: crypto.randomUUID(),
        pose: copiedWaypoint.pose,
        intervals: copiedWaypoint.intervals,
        split: copiedWaypoint.split,
        fixTranslation: copiedWaypoint.fixTranslation,
        fixHeading: copiedWaypoint.fixHeading,
        overrideIntervals: copiedWaypoint.overrideIntervals
      };
      const waypoints = [...activeTrajectory.params.waypoints];
      const selectedIndex =
        activeEditor === "waypoint"
          ? waypoints.findIndex((item) => item.uuid === selectedWaypointId)
          : -1;
      waypoints.splice(
        selectedIndex < 0 ? waypoints.length : selectedIndex + 1,
        0,
        waypoint
      );
      void perform(
        () =>
          serverSession.mutate(
            trajectoryPath(project.uuid, activeTrajectory.uuid),
            "PATCH",
            { params: { waypoints } },
            "application/merge-patch+json",
            snapshot.revision
          ),
        "Pasting waypoint"
      ).then((pasted) => {
        if (pasted) {
          setSelectedWaypointId(waypoint.uuid);
          setActiveEditor("waypoint");
        }
      });
    }
    window.addEventListener("copy", copyWaypoint);
    window.addEventListener("paste", pasteWaypoint);
    return () => {
      window.removeEventListener("copy", copyWaypoint);
      window.removeEventListener("paste", pasteWaypoint);
    };
  }, [
    activeEditor,
    activeTrajectory,
    pending,
    project,
    selectedWaypoint,
    selectedWaypointId,
    snapshot,
    state.connected,
    trajectoryLocked
  ]);

  async function openProject() {
    await perform(async () => {
      if (!isTauri()) {
        return serverSession.openProject();
      }
      const path = await open({
        title: "Open project",
        multiple: false,
        filters: [{ name: "Choreo project", extensions: ["chor"] }]
      });
      if (path === null) {
        setActionMessage(null);
        return;
      }
      return serverSession.openProject(path);
    }, "Opening project");
  }

  async function saveProject() {
    await perform(async () => {
      if (!isTauri() || state.status?.hasProjectPath) {
        return serverSession.save();
      }
      const path = await save({
        title: "Save project",
        filters: [{ name: "Choreo project", extensions: ["chor"] }]
      });
      if (path === null) {
        setActionMessage(null);
        return;
      }
      return serverSession.save(path);
    }, "Saving project");
  }

  async function saveProjectAs() {
    await perform(async () => {
      if (!isTauri()) {
        throw new Error("Save Project As is available in the desktop app.");
      }
      const path = await save({
        title: "Save project as",
        filters: [{ name: "Choreo project", extensions: ["chor"] }]
      });
      if (path === null) {
        setActionMessage(null);
        return;
      }
      return serverSession.save(path);
    }, "Saving project");
  }

  async function copyProjectDirectory() {
    await perform(async () => {
      const path = serverSession.getSnapshot().status?.projectDirectory;
      if (!path) {
        throw new Error("The project has no save directory.");
      }
      await navigator.clipboard.writeText(path);
    }, "Copying project directory");
  }

  async function openProjectDirectory() {
    await perform(async () => {
      if (!isTauri()) {
        throw new Error(
          "Opening the project directory requires the desktop app."
        );
      }
      const path = serverSession.getSnapshot().status?.projectDirectory;
      if (!path) {
        throw new Error("The project has no save directory.");
      }
      await invoke("open_in_explorer", { path });
    }, "Opening project directory");
  }

  async function exportDiagnosticReport() {
    await perform(async () => {
      if (!isTauri()) {
        throw new Error("Diagnostic reports are available in the desktop app.");
      }
      const current = serverSession.getSnapshot().snapshot;
      if (!current) {
        throw new Error("No project is open.");
      }
      await invoke("open_snapshot_diagnostic_file", {
        project: current.project,
        trajectories: current.trajectories
      });
    }, "Exporting diagnostic report");
  }

  function openDocumentSettings() {
    if (!project) {
      return;
    }
    setProjectNameDraft(project.name);
    setSettingsRevision(snapshot?.revision ?? null);
    setDriveTypeDraft(project.type);
    setRobotConfigDraft(structuredClone(project.config));
    setCodeGenDraft({ ...project.codegen });
    setActionError(null);
    setSettingsOpen(true);
  }

  async function chooseCodeGenFolder() {
    await perform(async () => {
      if (!isTauri()) {
        throw new Error(
          "Choosing a code generation folder requires the desktop app."
        );
      }
      const current = serverSession.getSnapshot();
      const projectDirectory = current.status?.projectDirectory;
      const projectId = current.snapshot?.project.uuid;
      if (!projectDirectory || !projectId) {
        throw new Error(
          "Save the project before choosing a code generation folder."
        );
      }
      const folder = await open({
        title: "Select a folder to output generated Java files",
        directory: true,
        multiple: false
      });
      if (!folder) {
        return;
      }
      const root = await invoke<string>("relative_codegen_folder", {
        projectDirectory,
        folder
      });
      const latest = serverSession.getSnapshot();
      if (
        latest.snapshot?.project.uuid !== projectId ||
        latest.status?.projectDirectory !== projectDirectory
      ) {
        throw new Error(
          "The project changed while choosing a code generation folder."
        );
      }
      setCodeGenDraft((currentDraft) => ({ ...currentDraft, root }));
    }, "Choosing code generation folder");
  }

  function changeDriveType(type: ProjectDocument["type"]) {
    setDriveTypeDraft(type);
    setRobotConfigDraft((current) => {
      if (!current) {
        return current;
      }
      const position = (x: number, y: number) => ({
        exp: `Translation2d(${x} m, ${y} m)`,
        val: { x, y }
      });
      const wheels = { ...current.wheels };
      if (type === "Differential" && !wheels.differential) {
        wheels.differential = { trackwidth: { exp: "0.6 m", val: 0.6 } };
      } else if (type === "Swerve" && !wheels.swerve) {
        wheels.swerve = {
          modules: [
            position(0.3, 0.3),
            position(0.3, -0.3),
            position(-0.3, 0.3),
            position(-0.3, -0.3)
          ]
        };
      }
      return { ...current, wheels };
    });
  }

  async function saveDocumentSettings() {
    if (!project || !robotConfigDraft) {
      return;
    }
    const currentSnapshot = serverSession.getSnapshot().snapshot;
    if (
      !currentSnapshot ||
      currentSnapshot.project.uuid !== project.uuid ||
      currentSnapshot.revision !== settingsRevision
    ) {
      setActionError(
        "The project changed while settings were open. Reopen settings before saving."
      );
      return;
    }
    const saved = await perform(
      () =>
        serverSession.mutate(
          `/api/v1/projects/${encodeURIComponent(project.uuid)}`,
          "PATCH",
          {
            name: projectNameDraft.trim(),
            type: driveTypeDraft,
            config: robotConfigDraft,
            codegen: codeGenDraft
          },
          "application/merge-patch+json"
        ),
      "Saving document settings"
    );
    if (saved) {
      setSettingsOpen(false);
    }
  }

  async function createProject() {
    if (
      state.status?.dirty &&
      !window.confirm("Create a new project and discard unsaved changes?")
    ) {
      return;
    }
    defaultProjectRequested.current = true;
    await perform(
      () => serverSession.createNewProject(createDefaultProject()),
      "Creating project"
    );
    setSelectedTrajectoryId("");
  }

  if (!project) {
    return (
      <main className={styles.workspace}>
        <header className={styles.topbar}>
          <div className={styles.brand}>Choreo</div>
          <span className={styles.connection}>
            {state.connected ? <CloudDone /> : <CloudOff />}
            {state.connected ? "Server connected" : "Connecting to server"}
          </span>
        </header>
        <section className={styles.openProject}>
          <div className={styles.openProjectContent}>
            <p className={styles.eyebrow}>PROJECT SESSION</p>
            <h1>New project</h1>
            <p className={styles.muted}>
              {state.connected
                ? "Preparing a new project."
                : "Waiting for the local Choreo server."}
            </p>
            <Button
              startIcon={<FolderOpen />}
              variant="contained"
              disabled={!state.connected || pending}
              onClick={() => void openProject()}
            >
              Open project
            </Button>
            {(actionError || state.error) && (
              <Alert severity="error">{actionError ?? state.error}</Alert>
            )}
            {pending && (
              <div className={styles.progressLine}>
                <CircularProgress size={16} /> {actionMessage}
              </div>
            )}
            {!state.connected && !state.error && (
              <p className={styles.muted}>
                Waiting for the local Choreo server.
              </p>
            )}
          </div>
        </section>
      </main>
    );
  }

  return (
    <main className={styles.workspace}>
      <ServerAppMenu
        open={mainMenuOpen}
        projectName={project.name}
        dirty={Boolean(state.status?.dirty)}
        persistenceBlocked={Boolean(state.status?.persistenceBlocked)}
        projectDirectory={state.status?.projectDirectory ?? null}
        onClose={() => setMainMenuOpen(false)}
        onOpenProject={() => void openProject()}
        onSaveProject={() => void saveProject()}
        onSaveProjectAs={() => void saveProjectAs()}
        onNewProject={() => void createProject()}
        onDocumentSettings={openDocumentSettings}
        onExportDiagnosticReport={() => void exportDiagnosticReport()}
        onCopyProjectDirectory={() => void copyProjectDirectory()}
        onOpenProjectDirectory={() => void openProjectDirectory()}
      />
      {codeGenError && (
        <Alert
          severity="error"
          action={
            <>
              <Button
                color="inherit"
                size="small"
                onClick={() => setCodeGenRetry((value) => value + 1)}
              >
                Retry
              </Button>
              <Button
                color="inherit"
                size="small"
                onClick={() => setCodeGenError(null)}
              >
                Dismiss
              </Button>
            </>
          }
          sx={{
            position: "fixed",
            top: 60,
            left: "25%",
            right: "25%",
            zIndex: 1400
          }}
        >
          {codeGenError}
        </Alert>
      )}
      <Dialog
        open={settingsOpen}
        onClose={() => setSettingsOpen(false)}
        fullWidth
        maxWidth="md"
      >
        <DialogTitle>Document Settings</DialogTitle>
        <div
          style={{
            display: "grid",
            gap: 16,
            gridTemplateColumns: "repeat(2, minmax(0, 1fr))",
            padding: "0 24px 16px"
          }}
        >
          <TextField
            label="Project name"
            value={projectNameDraft}
            onChange={(event) => setProjectNameDraft(event.target.value)}
          />
          <FormControl>
            <InputLabel id="drive-type-label">Drive type</InputLabel>
            <Select
              labelId="drive-type-label"
              label="Drive type"
              value={driveTypeDraft}
              onChange={(event) =>
                changeDriveType(event.target.value as ProjectDocument["type"])
              }
            >
              <MenuItem value="Swerve">Swerve</MenuItem>
              <MenuItem value="Differential">Differential</MenuItem>
            </Select>
          </FormControl>
          {robotConfigDraft && (
            <ServerRobotConfigEditor
              projectId={project.uuid}
              config={robotConfigDraft}
              driveType={driveTypeDraft}
              disabled={pending}
              onChange={setRobotConfigDraft}
            />
          )}
          <TextField
            label="Code generation root"
            value={codeGenDraft.root ?? ""}
            disabled={pending}
            onChange={(event) =>
              setCodeGenDraft({ ...codeGenDraft, root: event.target.value })
            }
          />
          <Button
            startIcon={<FolderOpen />}
            disabled={pending}
            onClick={() => void chooseCodeGenFolder()}
          >
            Choose code generation folder
          </Button>
          {(
            [
              ["genVars", "Generate variable accessors"],
              ["genTrajData", "Generate trajectory data"],
              ["useChoreoLib", "Use ChoreoLib"]
            ] as const
          ).map(([key, label]) => (
            <FormControlLabel
              key={key}
              label={label}
              control={
                <Checkbox
                  checked={codeGenDraft[key] ?? true}
                  disabled={pending}
                  onChange={(event) =>
                    setCodeGenDraft({
                      ...codeGenDraft,
                      [key]: event.target.checked
                    })
                  }
                />
              }
            />
          ))}
          <details style={{ gridColumn: "1 / -1" }}>
            <summary>Keyboard shortcuts</summary>
            <KeyboardShortcutsPanel />
          </details>
          {actionError && (
            <Alert severity="error" sx={{ gridColumn: "1 / -1" }}>
              {actionError}
            </Alert>
          )}
        </div>
        <DialogActions>
          <Button onClick={() => setSettingsOpen(false)}>Cancel</Button>
          <Button
            variant="contained"
            disabled={!projectNameDraft.trim() || pending}
            onClick={() => void saveDocumentSettings()}
          >
            Save
          </Button>
        </DialogActions>
      </Dialog>
      <div
        className={`${styles.editor} ${variablesOpen ? styles.withVariables : ""}`}
        style={
          {
            "--sidebar-width": `${featureWidth}px`,
            "--variables-width": `${variablesWidth}px`
          } as CSSProperties
        }
      >
        <div className={styles.sidebarPanel}>
          <ServerSidebar
            project={project}
            trajectories={trajectories}
            selectedTrajectoryId={selectedTrajectoryId}
            connected={state.connected}
            pending={pending}
            trajectoryLocked={trajectoryLocked}
            dirty={Boolean(state.status?.dirty)}
            hasProjectPath={Boolean(state.status?.hasProjectPath)}
            persistenceBlocked={Boolean(state.status?.persistenceBlocked)}
            selectedWaypointId={selectedWaypointId}
            selectedConstraintId={selectedConstraintId}
            selectedEventMarkerId={selectedEventMarkerId}
            onToggleMainMenu={() => setMainMenuOpen(true)}
            onSaveProject={() => void saveProject()}
            onSelectWaypoint={(id) => {
              setSelectedWaypointId(id);
              setMarkerTool(false);
              setConstraintTool(null);
              setActiveEditor("waypoint");
            }}
            onDeleteWaypoint={(id) => {
              const index = activeTrajectory?.params.waypoints.findIndex(
                (waypoint) => waypoint.uuid === id
              );
              const waypoint = activeTrajectory?.params.waypoints.find(
                (item) => item.uuid === id
              );
              if (waypoint && index !== undefined && index >= 0) {
                void deleteWaypoint(waypoint, index);
              }
            }}
            onReorderWaypoints={(source, destination) =>
              void reorderWaypoints(source, destination)
            }
            onSelectConstraint={(id) => {
              setSelectedConstraintId(id);
              setMarkerTool(false);
              setConstraintTool(null);
              setActiveEditor("constraint");
            }}
            onSelectEventMarker={(id) => {
              setSelectedEventMarkerId(id);
              setMarkerTool(false);
              setConstraintTool(null);
              setActiveEditor("marker");
            }}
            onAddTrajectory={() => void addTrajectory()}
            onAddConstraint={(type) => void addConstraint(type)}
            onToggleConstraint={(id, enabled) =>
              void toggleConstraint(id, enabled)
            }
            onDeleteConstraint={(id) => void deleteConstraint(id)}
            onAddEventMarker={() => void addEventMarker()}
            onDeleteEventMarker={(id) => void deleteEventMarker(id)}
            onUndo={() => void perform(() => serverSession.undo(), "Undoing")}
            onRedo={() => void perform(() => serverSession.redo(), "Redoing")}
            onDuplicateTrajectory={(trajectory) =>
              void duplicateTrajectory(trajectory)
            }
          />
          <PanelResizer
            label="Resize features panel"
            width={featureWidth}
            min={FEATURE_MIN_WIDTH}
            max={FEATURE_MAX_WIDTH}
            direction={1}
            onResize={setFeatureWidth}
          />
        </div>

        <section className={styles.editorMain}>
          {activeTrajectory ? (
            <>
              <div
                className={
                  variablesOpen ? styles.navbarWithVariables : undefined
                }
              >
                <ServerNavbar
                  waypointType={placementType}
                  constraintType={trajectoryLocked ? null : constraintTool}
                  markerTool={
                    markerTool &&
                    !trajectoryLocked &&
                    !pending &&
                    state.connected
                  }
                  pending={pending || trajectoryLocked}
                  connected={state.connected}
                  onWaypointTypeChange={selectWaypointTool}
                  onConstraintTypeChange={(type) => {
                    setConstraintTool(type);
                    setMarkerTool(false);
                    setPlacementType(null);
                    setActiveEditor(type === null ? "waypoint" : "none");
                  }}
                  onMarkerToolChange={(selected) => {
                    setMarkerTool(selected);
                    setConstraintTool(null);
                    setPlacementType(null);
                    setActiveEditor(selected ? "none" : "waypoint");
                  }}
                />
              </div>
              {(actionError || state.error) && (
                <Alert
                  severity="error"
                  onClose={() => {
                    setActionError(null);
                    serverSession.clearError();
                  }}
                >
                  {actionError ?? state.error}
                </Alert>
              )}
              {gradientUnavailable && (
                <Alert severity="warning">
                  The linear velocity gradient requires positive motor free
                  speed, gearing, and wheel radius.
                </Alert>
              )}
              {activeGeneration ? (
                <div className={styles.generationStatus}>
                  {activeGeneration.progress?.message ??
                    activeGeneration.status}
                </div>
              ) : (
                state.lastEvent?.type.startsWith("generation.") &&
                "trajectoryId" in state.lastEvent &&
                state.lastEvent.trajectoryId === activeTrajectory.uuid && (
                  <div className={styles.generationStatus}>
                    {("message" in state.lastEvent &&
                      state.lastEvent.message) ||
                      ("status" in state.lastEvent
                        ? state.lastEvent.status
                        : "Generation update")}
                    {state.lastEvent.type === "generation.progress" &&
                      typeof state.lastEvent.progress === "number" && (
                        <span>
                          {Math.round(state.lastEvent.progress * 100)}%
                        </span>
                      )}
                  </div>
                )
              )}
              <div className={styles.canvasArea}>
                <div
                  className={`${styles.fieldViewport} ${variablesOpen ? styles.fieldViewportWithPanel : ""}`}
                >
                  <ServerFieldCanvas
                    waypoints={activeTrajectory.params.waypoints}
                    selectedWaypointId={selectedWaypointId}
                    constraintType={trajectoryLocked ? null : constraintTool}
                    markerTool={markerTool && !trajectoryLocked}
                    waypointToolSelected={placementType !== null}
                    editable={!trajectoryLocked && !pending && state.connected}
                    bumperVertices={bumperVertices}
                    samples={displayedSamples}
                    splits={
                      previewSamples
                        ? []
                        : (activeTrajectory.output?.splits ?? [])
                    }
                    robotConfig={project.config}
                    pathGradient={gradientUnavailable ? "None" : pathGradient}
                    robotPose={
                      animatedPose
                        ? {
                            x: animatedPose.x,
                            y: animatedPose.y,
                            heading: animatedPose.rot
                          }
                        : undefined
                    }
                    eventMarkers={fieldMarkers}
                    selectedEventMarkerId={selectedEventMarkerId}
                    visibleLayers={visibleLayers}
                    focusRange={focusRange}
                    onAddWaypoint={(x, y) => void addWaypoint(x, y)}
                    onSelectWaypoint={(id) => {
                      setSelectedWaypointId(id);
                      setActiveEditor("waypoint");
                    }}
                    onSelectEventMarker={(id) => {
                      setSelectedEventMarkerId(id);
                      setMarkerTool(false);
                      setConstraintTool(null);
                      setActiveEditor("marker");
                    }}
                    onAddEventMarker={(waypointId) =>
                      void addEventMarker(waypointId)
                    }
                    onDragWaypoint={dragWaypoint}
                    onAddConstraint={(type, startIndex, endIndex) =>
                      void addConstraint(type, startIndex, endIndex)
                    }
                  />
                  <ServerFieldControls
                    visibleLayers={visibleLayers}
                    waypoints={activeTrajectory.params.waypoints.map(
                      (waypoint) => waypoint.pose.val.translation
                    )}
                    pending={pending}
                    connected={state.connected}
                    generating={generationActive}
                    focusRange={focusRange}
                    onFocusRangeChange={([start, end]) =>
                      setFocusRanges((ranges) => ({
                        ...ranges,
                        [selectedTrajectoryId]: {
                          start,
                          end,
                          count: waypointCount
                        }
                      }))
                    }
                    pathGradient={pathGradient}
                    onPathGradientChange={changePathGradient}
                    onToggleLayer={toggleLayer}
                    onGenerate={() => void generateTrajectory(activeTrajectory)}
                    onCancelGeneration={() => void cancelGeneration()}
                  />
                  {constraintTool === null &&
                    activeEditor === "waypoint" &&
                    selectedWaypoint && (
                      <FloatingFeaturePanel
                        container={floatingArea}
                        initialX={featureWidth}
                        title={`Waypoint ${activeTrajectory.params.waypoints.indexOf(selectedWaypoint) + 1}`}
                      >
                        <ServerWaypointEditor
                          key={selectedWaypoint.uuid}
                          index={activeTrajectory.params.waypoints.indexOf(
                            selectedWaypoint
                          )}
                          isLast={
                            activeTrajectory.params.waypoints.indexOf(
                              selectedWaypoint
                            ) ===
                            activeTrajectory.params.waypoints.length - 1
                          }
                          waypoint={selectedWaypoint}
                          variables={project.variables.variables}
                          disabled={
                            pending || !state.connected || trajectoryLocked
                          }
                          onOptionsChange={(options) =>
                            void patchWaypointOptions(selectedWaypoint, options)
                          }
                          onDelete={() =>
                            void deleteWaypoint(
                              selectedWaypoint,
                              activeTrajectory.params.waypoints.indexOf(
                                selectedWaypoint
                              )
                            )
                          }
                          onSave={(pose) =>
                            patchWaypoint(selectedWaypoint, pose)
                          }
                          onCreatePoseVariable={(name) =>
                            void createPoseVariable(selectedWaypoint, name)
                          }
                        />
                      </FloatingFeaturePanel>
                    )}
                  {constraintTool === null &&
                    activeEditor === "constraint" &&
                    selectedConstraint && (
                      <FloatingFeaturePanel
                        container={floatingArea}
                        initialX={featureWidth}
                        wide
                        title={selectedConstraint.data.type.replace(
                          /([a-z])([A-Z])/g,
                          "$1 $2"
                        )}
                      >
                        <ServerConstraintEditor
                          constraint={selectedConstraint}
                          points={activeTrajectory.params.waypoints}
                          disabled={
                            pending || !state.connected || trajectoryLocked
                          }
                          onChange={(data) =>
                            patchConstraint(selectedConstraint, data)
                          }
                          onScopeChange={(from, to) =>
                            void patchConstraintScope(
                              selectedConstraint,
                              from,
                              to
                            )
                          }
                        />
                      </FloatingFeaturePanel>
                    )}
                  {constraintTool === null &&
                    activeEditor === "marker" &&
                    selectedEventMarker && (
                      <FloatingFeaturePanel
                        container={floatingArea}
                        initialX={featureWidth}
                        title="Event Marker"
                      >
                        <ServerEventMarkerEditor
                          marker={selectedEventMarker}
                          points={activeTrajectory.params.waypoints}
                          disabled={
                            pending || !state.connected || trajectoryLocked
                          }
                          onChange={(patch) =>
                            patchEventMarker(selectedEventMarker, patch)
                          }
                        />
                      </FloatingFeaturePanel>
                    )}
                </div>
              </div>
            </>
          ) : (
            <div className={styles.noTrajectory}>
              <h2>Select or add a trajectory</h2>
              <Button startIcon={<Add />} onClick={() => void addTrajectory()}>
                Add trajectory
              </Button>
            </div>
          )}
        </section>
        <div className={styles.rightRail}>
          <div
            className={styles.rightRailTabs}
            role="tablist"
            aria-label="Right-side panels"
          >
            <Tooltip
              title={variablesOpen ? "Close variables" : "Open variables"}
            >
              <IconButton
                id="variables-tab"
                role="tab"
                aria-label="Variables"
                aria-controls="variables-panel"
                aria-selected={variablesOpen}
                aria-expanded={variablesOpen}
                onClick={() => setVariablesOpen(!variablesOpen)}
              >
                <TableChart />
              </IconButton>
            </Tooltip>
          </div>
        </div>
        <div
          id="variables-panel"
          className={styles.variablePanel}
          role="tabpanel"
          aria-labelledby="variables-tab"
          hidden={!variablesOpen}
        >
          <PanelResizer
            label="Resize variables panel"
            width={variablesWidth}
            min={VARIABLES_MIN_WIDTH}
            max={VARIABLES_MAX_WIDTH}
            direction={-1}
            onResize={setVariablesWidth}
          />
          <ServerVariablesPanel
            variables={project.variables.variables}
            order={
              project.variables.order ??
              Object.keys(project.variables.variables).sort()
            }
            disabled={pending || !state.connected}
            onExpressionChange={(id, expression) =>
              patchVariable(id, { expression })
            }
            onNameChange={(id, name) => void patchVariable(id, { name })}
            onAdd={(variable) => void addVariable(variable)}
            onDelete={(id) => void deleteVariable(id)}
            onReorder={(order) => void reorderVariables(order)}
          />
        </div>
        <div ref={setFloatingArea} className={styles.floatingArea} />
      </div>
      <ServerPathAnimationPanel
        key={selectedTrajectoryId}
        samples={outputSamples}
        waypointTimes={activeTrajectory?.output?.waypoints ?? []}
        waypoints={activeTrajectory?.snapshot?.waypoints ?? []}
        markers={timedMarkers}
        selectedMarkerId={selectedEventMarkerId}
        timestamp={animationTimestamp}
        onChange={setAnimationTimestamp}
      />
      <nav className={styles.studioBar} aria-label="Studios">
        <Tooltip title="Generate all">
          <span>
            <IconButton
              aria-label="Generate all"
              disabled={
                !state.connected || pending || trajectories.length === 0
              }
              onClick={generateAll}
            >
              <Polyline />
            </IconButton>
          </span>
        </Tooltip>
        <Tooltip title="Generate all outdated">
          <span>
            <IconButton
              aria-label="Generate all outdated"
              disabled={
                !state.connected || pending || trajectories.length === 0
              }
              onClick={generateAllOutdated}
            >
              <ShapeLine />
            </IconButton>
          </span>
        </Tooltip>
        <Tooltip title="Add trajectory">
          <span>
            <IconButton
              aria-label="Add trajectory"
              disabled={!state.connected || pending}
              onClick={() => void addTrajectory()}
            >
              <Add />
            </IconButton>
          </span>
        </Tooltip>
        <div className={styles.studioTabs} role="tablist" aria-label="Studios">
          {trajectories.map((trajectory) => (
            <div
              className={`${styles.studioTab} ${trajectory.uuid === selectedTrajectoryId ? styles.activeStudioTab : ""}`}
              key={trajectory.uuid}
            >
              {renamingTrajectoryId === trajectory.uuid ? (
                <TextField
                  autoFocus
                  size="small"
                  defaultValue={trajectory.name}
                  slotProps={{
                    htmlInput: { "aria-label": `Rename ${trajectory.name}` }
                  }}
                  onBlur={(event) => {
                    void renameTrajectory(trajectory, event.target.value);
                    setRenamingTrajectoryId("");
                  }}
                  onKeyDown={(event) => {
                    if (
                      event.key === "Enter" &&
                      event.target instanceof HTMLInputElement
                    ) {
                      event.target.blur();
                    } else if (event.key === "Escape") {
                      setRenamingTrajectoryId("");
                    }
                  }}
                />
              ) : (
                <button
                  type="button"
                  role="tab"
                  aria-selected={trajectory.uuid === selectedTrajectoryId}
                  onClick={() => setSelectedTrajectoryId(trajectory.uuid)}
                  onDoubleClick={() => {
                    if (
                      state.connected &&
                      !pending &&
                      !isTrajectoryLocked(trajectory.uuid)
                    ) {
                      setRenamingTrajectoryId(trajectory.uuid);
                    }
                  }}
                >
                  <Route fontSize="small" />
                  <span>{trajectory.name}</span>
                </button>
              )}
              <Tooltip title="Trajectory options">
                <span>
                  <IconButton
                    size="small"
                    aria-label={`Options for ${trajectory.name}`}
                    disabled={!state.connected || pending}
                    onClick={(event) =>
                      setTabMenu({ anchor: event.currentTarget, trajectory })
                    }
                  >
                    <MoreVert fontSize="small" />
                  </IconButton>
                </span>
              </Tooltip>
            </div>
          ))}
        </div>
        <Menu
          anchorEl={tabMenu?.anchor}
          open={Boolean(tabMenu)}
          onClose={() => setTabMenu(null)}
        >
          <MenuItem
            onClick={() => {
              if (tabMenu) {
                setPathConfigId(tabMenu.trajectory.uuid);
              }
              setTabMenu(null);
            }}
          >
            Path Config
          </MenuItem>
          <MenuItem
            disabled={
              tabMenu !== null &&
              Boolean(isTrajectoryLocked(tabMenu.trajectory.uuid))
            }
            onClick={() => {
              if (tabMenu) {
                setRenamingTrajectoryId(tabMenu.trajectory.uuid);
              }
              setTabMenu(null);
            }}
          >
            Rename
          </MenuItem>
          <MenuItem
            onClick={() => {
              if (tabMenu) {
                void duplicateTrajectory(tabMenu.trajectory);
              }
              setTabMenu(null);
            }}
          >
            Duplicate
          </MenuItem>
          <MenuItem
            disabled={
              tabMenu !== null &&
              Boolean(isTrajectoryLocked(tabMenu.trajectory.uuid))
            }
            onClick={() => {
              if (tabMenu) {
                void deleteTrajectory(tabMenu.trajectory);
              }
              setTabMenu(null);
            }}
          >
            Delete
          </MenuItem>
        </Menu>
        <Dialog
          open={Boolean(pathConfigTrajectory)}
          onClose={() => setPathConfigId("")}
          aria-labelledby="path-config-title"
        >
          <DialogTitle id="path-config-title">Path Config</DialogTitle>
          <DialogContent>
            {project && pathConfigTrajectory && (
              <ServerExpressionInput
                title="dt"
                ariaLabel="Target interval"
                value={pathConfigTrajectory.params.targetDt}
                enabled={
                  state.connected &&
                  !pending &&
                  !isTrajectoryLocked(pathConfigTrajectory.uuid)
                }
                onCommit={(value) =>
                  perform(
                    () =>
                      serverSession.mutate(
                        trajectoryPath(project.uuid, pathConfigTrajectory.uuid),
                        "PATCH",
                        { params: { targetDt: { exp: value.exp } } },
                        "application/merge-patch+json"
                      ),
                    "Updating target interval"
                  )
                }
              />
            )}
          </DialogContent>
          <DialogActions>
            <Button onClick={() => setPathConfigId("")}>Close</Button>
          </DialogActions>
        </Dialog>
      </nav>
    </main>
  );
}

export default ServerWorkspace;
