const NUMBER = String.raw`[+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?`;
const LENGTH_UNIT = "(?:m|meter)";
const ANGLE_UNIT = "(?:rad|radian)";
const SEPARATOR = String.raw`(?:\s+|\s*\*\s*)`;
const poseLiteral = new RegExp(
  String.raw`^\s*Pose2d\s*\(\s*(${NUMBER})${SEPARATOR}${LENGTH_UNIT}\s*,\s*(${NUMBER})${SEPARATOR}${LENGTH_UNIT}\s*,\s*(${NUMBER})${SEPARATOR}${ANGLE_UNIT}\s*\)\s*$`
);
const poseHeading = new RegExp(
  String.raw`^(\s*Pose2d\s*\(\s*${NUMBER}${SEPARATOR}${LENGTH_UNIT}\s*,\s*${NUMBER}${SEPARATOR}${LENGTH_UNIT}\s*,\s*)${NUMBER}${SEPARATOR}${ANGLE_UNIT}(\s*\)\s*)$`
);
const poseTranslation = new RegExp(
  String.raw`^(\s*Pose2d\s*\(\s*)${NUMBER}${SEPARATOR}${LENGTH_UNIT}\s*,\s*${NUMBER}${SEPARATOR}${LENGTH_UNIT}(\s*,\s*${NUMBER}${SEPARATOR}${ANGLE_UNIT}\s*\)\s*)$`
);

export function isLiteralWaypointPose(expression: string): boolean {
  const match = poseLiteral.exec(expression);
  return (
    match !== null &&
    match.slice(1).every((value) => Number.isFinite(Number(value)))
  );
}

export function literalWaypointPose(
  x: number,
  y: number,
  heading: number
): string {
  return `Pose2d(${x} m, ${y} m, ${heading} rad)`;
}

export function roundWaypointDragValue(value: number): number {
  const rounded = Math.round(value * 10000) / 10000;
  return rounded === 0 ? 0 : rounded;
}

export function replaceLiteralWaypointTranslation(
  expression: string,
  x: number,
  y: number
): string | null {
  if (
    !isLiteralWaypointPose(expression) ||
    !Number.isFinite(x) ||
    !Number.isFinite(y)
  ) {
    return null;
  }
  const match = poseTranslation.exec(expression);
  return match ? `${match[1]}${x} m, ${y} m${match[2]}` : null;
}

export function replaceLiteralWaypointHeading(
  expression: string,
  heading: number
): string | null {
  if (!isLiteralWaypointPose(expression) || !Number.isFinite(heading)) {
    return null;
  }
  const match = poseHeading.exec(expression);
  return match ? `${match[1]}${heading} rad${match[2]}` : null;
}
