# v3->v4
## General
* field names are all mixedCase
* Persistent UUIDs added throughout to give document objects consistent identity across frontend and backend:
   * project file root
   * trajectory file root
   * Waypoints, constraints, event markers are now given UUIDs.
   * Constraints and event markers refer to waypoints by `"first" | "last" | {"uuid":"waypointUUID"}`
* Trajectory parameter snapshots retain their expression structures. Robot config
  snapshots instead store the evaluated values used for generation.

## UUID representation
* UUIDs use canonical 8-4-4-4-12 hexadecimal strings in persisted files and API resource identifiers.

## Shared
* `Expr`:
The `val` is the value of the expression string in a base SI unit which is usage-dependent.
```json
{
    "exp": "2 m",
    "val": 2.0
}
```
* `Translation2e`:
```json
{
    "x": { "exp": "2 m", "val": 2.0 },
    "y": { "exp": "1 m", "val": 1.0 }
}
```
* `Rotation2e`:
```json
{
    "radians": { "exp": "90 deg", "val": 1.5707963267948966 }
}
```
* `Pose2e`:
```json
{
    "translation": {
        "x": { "exp": "2 m", "val": 2.0 },
        "y": { "exp": "1 m", "val": 1.0 }
    },
    "rotation": {
        "radians": { "exp": "90 deg", "val": 1.5707963267948966 }
    }
}
```
* `Region2e`:
Based on WPILib's Rectangle2d structure, but called Region2e because it's sometimes interpreted as the ellipse inscribed in that rectangle.
```json
{
    "center": { // a Pose2e
        "translation": {
            "x": { "exp": "2 m", "val": 2.0 },
            "y": { "exp": "1 m", "val": 1.0 }
        },
        "rotation": {
            "radians": { "exp": "45 deg", "val": 0.7853981633974483 }
        }
    },
    "xWidth": { "exp": "3 m", "val": 3.0 },
    "yWidth": { "exp": "2 m", "val": 2.0 }
}
```
* `Polygon2e`:
A polygon defined by a list of vertices, each Translation2e.
```json
{
    "vertices": [
        { "x": { "exp": "0 m", "val": 0.0 }, "y": { "exp": "0 m", "val": 0.0 } },
        { "x": { "exp": "1 m", "val": 1.0 }, "y": { "exp": "0 m", "val": 0.0 } },
        { "x": { "exp": "1 m", "val": 1.0 }, "y": { "exp": "1 m", "val": 1.0 } }
    ]
}
```

## Trajectory
Structure
```json
{
    "uuid": string,
    "name": "filename", //without .traj or directory
    "version": 4,
    "config": null,// copy of the robot config from last generation. null if never generated.
    "snapshot": null,//copy of parameters from last generation. null if never generated.
    "params": {}, //current parameters
    "output": null, //required; null until the trajectory has been generated
    "events": []
}
```
When non-null, `output` has this structure. The only way to change it is via regeneration:
```json
{
  "sampleType": "Swerve" | "Differential",
  "waypoints": [0.0, timeOfIntermediateWaypoints..., timeOfFinalWaypoint],
  "splits": [0, indexOfNextSplitStartWaypoint],
  "trajectory": HolonomicTrajectory | DifferentialTrajectory
}
```
Note:
1. Trajectory total time should be accessed via the last element of `output.waypoints`.
2. Number of segments is `length(output.splits)`



* Samples are now using the official WPILib serialization of HolonomicSample and DifferentialSample (and their `Trajectory`), such as
```json
{"samples":[
{
  "time": 1.0,
  "pose": {
    "translation": { "x": 2.0, "y": 3.0 },
    "rotation": { "radians": 0.5 }
  },
  "velocity": { "vx": 1.0, "vy": 0.0, "omega": 0.1 },
  "acceleration": { "ax": 0.0, "ay": 0.0, "alpha": 0.0 }
}
]}

```

* Sample forces are removed, to be calculated dynamically if needed.
* Differential samples additionally contain `leftVelocity` and `rightVelocity`.
### Waypoints
* Waypoints have `x`, `y`, and `heading` removed and replaced with a `pose: Pose2e` property.
* Waypoints with `fixHeading` true and `fixTranslation` false are now valid, allowing the heading to be fixed independently of the translation.
### Event Markers
Structure:
```json
{
  "uuid": "...",
  "name": "Score",
  "from": {
    "target": {
      "uuid": "<waypoint UUID>"
    },
    "targetTime": 2.35, // must be present, value is null if not generated since waypoint was added.
    "offset": {
      "exp": "0.1 s",
      "val": 0.1
    }
  }
}
```
* `target` is required and identifies a waypoint with `"first"`, `"last"`, or
  `{ "uuid": "waypointUUID" }`.
* PathPlanner command tree payloads are removed.

### Constraints
Within `data`, constraint properties are now serialized adjacent to the `type` tag. Instead of:
```json
{
  "type": "MaxLinearVelocity",
  "props": { "max": { "exp": "2 m/s", "val": 2 } }
}
```
it's
```json
{
  "type": "MaxLinearVelocity",
  "max": { "exp": "2 m/s", "val": 2 }
}
```
A full Constraint is therefore serialized as:
```json
{
  "uuid": "constraintUUID",
  "from": "first",
  "to": "last", // optional, though some constraints need it because they only apply to segments
  "data": {
    "type": "MaxLinearVelocity",
    "max": { "exp": "2 m/s", "val": 2 }
  },
  "enabled": true
}
```
The v4 constraint variants are `MaxLinearVelocity`, `MaxAngularVelocity`, `KeepInCircle`,
and `Heading`, with more to be added as part of v4 before it is finalized.
`KeepInCircle.circle` is an `EllipseExpr`: its cached value uses WPILib's
`Ellipse2d` JSON shape with a pose center and equal positive semi-axes.

## Project

### Robot Config
The project stores a nullable cache of the last evaluated robot config. The
standalone variables document beside the project is authoritative; its `config`
namespace defines the config and exactly one drive-kind subnamespace. The cache
contains SI values, including the drive type derived from that subnamespace,
and may be stale when the variables document has errors. Trajectory config
snapshots retain the evaluated values used for generation.

The `wheels` object contains exactly one configuration matching `driveType`.
Swerve module positions and bumpers are polygons. Mecanum retains four named
wheel positions; differential uses a track width. Example:
```json
{
  "driveType": "Swerve",
  "mass": 56.69904625,
  "inertia": 5.0,
  "gearing": 6.75,
  "radius": 0.0508,
  "cof": 1.2,
  "wheels": {
    "swerve": {
      "modules": {
        "vertices": [
          { "x": 0.2794, "y": 0.2794 },
          { "x": 0.2794, "y": -0.2794 },
          { "x": -0.2794, "y": -0.2794 },
          { "x": -0.2794, "y": 0.2794 }
        ]
      }
    }
  },
  "bumpers": {
    "vertices": [
      { "x": 0.4064, "y": 0.2794 },
      { "x": 0.4064, "y": -0.2794 },
      { "x": -0.4064, "y": -0.2794 },
      { "x": -0.4064, "y": 0.2794 }
    ]
  },
  "motor": {
    "freeSpeed": 628.3185307,
    "stallTorque": 1.2,
    "kT": 0.018,
    "kV": 0.02,
    "supplyLimit": 40.0,
    "statorLimit": 80.0
  }
}
```

### Variables
Variable and config declarations are stored in the separate text document,
not in the project JSON. Declaration order is significant: expressions refer
only to earlier declarations, using fully qualified namespace paths.

### Codegen
The code generation schema has not changed since v3. The fields are `root`,
`genVars`, `genTrajData`, and `useChoreoLib`.

### Generation Features
The unused list of `generationFeatures` is removed.

## Progress Messages
The v4 document schemas also define versioned JSON progress messages:

* `incompleteTrajectory`: a base64-encoded WPILib struct-array sample update,
  with drive type, sample count, struct type, and struct size.
* `diagnostic`: diagnostic text in `payload.text`.
* `error`: an error message in `payload.message`.
* `completeTrajectory`: the generated trajectory file JSON string in
  `payload.trajectoryFile`.

All progress messages have `version: 1` and an `event` discriminator.
