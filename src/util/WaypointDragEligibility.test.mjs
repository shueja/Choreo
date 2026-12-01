import assert from "node:assert/strict";
import { test } from "node:test";
import {
  isLiteralWaypointPose,
  literalWaypointPose,
  roundWaypointDragValue,
  replaceLiteralWaypointTranslation,
  replaceLiteralWaypointHeading
} from "./WaypointDragEligibility.ts";

test("accepts direct signed unit-literal poses", () => {
  assert.equal(
    isLiteralWaypointPose("Pose2d(-1.5 m, 2e-3 meter, +1 radian)"),
    true
  );
});

test("accepts explicitly multiplied unit literals", () => {
  assert.equal(
    isLiteralWaypointPose("Pose2d(1 * m, 2 * meter, 3 * rad)"),
    true
  );
});

test("rejects non-meter translation literals", () => {
  assert.equal(isLiteralWaypointPose("Pose2d(1 ft, 2 m, 0 rad)"), false);
  assert.equal(isLiteralWaypointPose("Pose2d(1 m, 2 cm, 0 rad)"), false);
});

test("rejects non-radian heading literals", () => {
  assert.equal(isLiteralWaypointPose("Pose2d(1 m, 2 m, 90 deg)"), false);
});

test("rejects expressions using variables", () => {
  assert.equal(isLiteralWaypointPose("Pose2d(targetX, 2 m, 90 deg)"), false);
});

test("rejects arithmetic in a pose argument", () => {
  assert.equal(
    isLiteralWaypointPose("Pose2d(1 m, 2 m, 30 deg + 15 deg)"),
    false
  );
});

test("rejects geometry chains", () => {
  assert.equal(
    isLiteralWaypointPose("Pose2d(1 m, 2 m, 0 rad).TransformBy(Transform2d())"),
    false
  );
});

test("rejects mismatched and missing units", () => {
  assert.equal(isLiteralWaypointPose("Pose2d(1 s, 2 m, 0 rad)"), false);
  assert.equal(isLiteralWaypointPose("Pose2d(1, 2 m, 0 rad)"), false);
});

test("rejects malformed expressions", () => {
  assert.equal(isLiteralWaypointPose("Pose2d(1 m,"), false);
});

test("formats evaluated poses as draggable unit literals", () => {
  const expression = literalWaypointPose(-1.5, 2, -0.75);
  assert.equal(expression, "Pose2d(-1.5 m, 2 m, -0.75 rad)");
  assert.equal(isLiteralWaypointPose(expression), true);
});

test("replaces heading without changing translation literals", () => {
  assert.equal(
    replaceLiteralWaypointHeading(
      "Pose2d(-1.25 meter, 2.5 * m, 1 radian)",
      -0.5
    ),
    "Pose2d(-1.25 meter, 2.5 * m, -0.5 rad)"
  );
});

test("rounds drag values to four decimal places", () => {
  assert.equal(roundWaypointDragValue(2.34567), 2.3457);
  assert.equal(roundWaypointDragValue(-2.34567), -2.3457);
  assert.equal(roundWaypointDragValue(0.00001), 0);
  assert.equal(roundWaypointDragValue(-0.00001), 0);
});

test("replaces translation without changing the heading literal", () => {
  assert.equal(
    replaceLiteralWaypointTranslation(
      "Pose2d(-1.25 meter, 2.5 * m, 0.123456 radian)",
      3,
      4
    ),
    "Pose2d(3 m, 4 m, 0.123456 radian)"
  );
});

test("does not replace translation in non-meter poses", () => {
  assert.equal(
    replaceLiteralWaypointTranslation("Pose2d(1 ft, 2 m, 0 rad)", 3, 4),
    null
  );
});

test("does not replace heading in non-literal poses", () => {
  assert.equal(
    replaceLiteralWaypointHeading("Pose2d(targetX, 2 m, 0 rad)", 1),
    null
  );
});
