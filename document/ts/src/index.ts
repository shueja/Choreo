import type { ConstraintData } from "./constraints";
export { PROJECT_SCHEMA_VERSION } from "./ProjectSchemaVersion";
export { TRAJ_SCHEMA_VERSION } from "./TrajSchemaVersion";
export type {
  ConstraintData,
  ConstraintDataTypeMap,
  ConstraintKey,
  DataMap,
  DataPropsList,
  IConstraintData
} from "./constraints";

export type Expr = { exp: string; val: number };

export type WaypointIDX = number | "first" | "last";

export interface Constraint {
  from: WaypointIDX;
  to?: WaypointIDX;
  data: ConstraintData;
  enabled: boolean;
}

export interface SwerveSample {
  t: number;
  x: number;
  y: number;
  heading: number;
  vx: number;
  vy: number;
  omega: number;
  ax: number;
  ay: number;
  alpha: number;
  fx?: [number, number, number, number];
  fy?: [number, number, number, number];
}

export interface DifferentialSample {
  t: number;
  x: number;
  y: number;
  heading: number;
  vl: number;
  vr: number;
  omega: number;
  al: number;
  ar: number;
  alpha: number;
  fl: number;
  fr: number;
}

export type GroupCommand = {
  type: "deadline" | "parallel" | "race" | "sequential";
  data: {
    commands: PplibCommand[];
  };
};
export type WaitCommand = {
  type: "wait";
  data: {
    waitTime: Expr;
  };
};
export type NamedCommand = {
  type: "named";
  data: {
    name: string | null;
  };
};

export type PplibCommand = WaitCommand | GroupCommand | NamedCommand;

export type ServerVariableType =
  | "Quantity"
  | "Pose2d"
  | "Translation2d"
  | "Polygon2d"
  | "Rotation2d"
  | "Transform2d"
  | "Twist2d"
  | "Rectangle2d"
  | "Ellipse2d";

export type ServerGeometryType = Exclude<ServerVariableType, "Quantity">;

export interface ServerGeometryExpression {
  exp: string;
  val: unknown;
}

export interface ServerRobotConfig {
  mass: Expr;
  inertia: Expr;
  gearing: Expr;
  radius: Expr;
  cof: Expr;
  wheels: {
    differential?: { trackwidth: Expr };
    swerve?: { modules: ServerGeometryExpression[] };
    mecanum?: {
      frontLeft: ServerGeometryExpression;
      frontRight: ServerGeometryExpression;
      backLeft: ServerGeometryExpression;
      backRight: ServerGeometryExpression;
    };
  };
  bumpers: ServerGeometryExpression;
  motor: {
    freeSpeed: Expr;
    stallTorque: Expr;
    kT: Expr;
    kV: Expr;
    supplyLimit: Expr;
    statorLimit: Expr;
  };
}

export interface ServerCodeGenConfig {
  root?: string;
  genVars?: boolean;
  genTrajData?: boolean;
  useChoreoLib?: boolean;
}

export interface ServerVariable {
  name: string;
  namespacePath: string;
  expression: string;
  type: ServerVariableType;
  dimension?: Record<string, number>;
  value: unknown;
}

export interface ProjectDocument {
  uuid: string;
  name: string;
  version: number;
  type: "Swerve" | "Differential";
  variables: {
    variables: Record<string, ServerVariable>;
    order: string[];
  };
  config: ServerRobotConfig;
  codegen: ServerCodeGenConfig;
  [key: string]: unknown;
}

export interface ServerConstraintDocument {
  uuid: string;
  from: { uuid: string } | "first" | "last";
  to?: { uuid: string } | "first" | "last";
  data: { type: string; [key: string]: unknown };
  enabled: boolean;
}

export interface ServerEventMarkerDocument {
  uuid: string;
  name: string;
  from: {
    target: { uuid: string } | "first" | "last";
    targetTime: number | null;
    offset: Expr;
  };
  event?: PplibCommand | null;
}

export interface ServerTrajectorySample {
  time: number;
  pose: {
    translation: { x: number; y: number };
    rotation: { radians: number };
  };
  velocity: { vx: number; vy: number; omega: number };
  acceleration: { ax: number; ay: number; alpha: number };
  leftVelocity?: number;
  rightVelocity?: number;
}

export interface ServerWaypoint {
  uuid: string;
  pose: {
    exp: string;
    val: {
      translation: { x: number; y: number };
      rotation: { radians: number };
    };
  };
  intervals: number;
  split: boolean;
  fixTranslation: boolean;
  fixHeading: boolean;
  overrideIntervals: boolean;
}

export interface TrajectoryDocument {
  uuid: string;
  name: string;
  params: {
    waypoints: ServerWaypoint[];
    constraints: ServerConstraintDocument[];
    targetDt: { exp: string; val: number };
  };
  snapshot?: { waypoints: ServerWaypoint[] } | null;
  output: {
    splits?: number[];
    waypoints?: number[];
    trajectory?: {
      samples?: ServerTrajectorySample[];
    };
    [key: string]: unknown;
  } | null;
  events: ServerEventMarkerDocument[];
  [key: string]: unknown;
}
