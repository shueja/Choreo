const NUMBER = String.raw`[+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?`;
const LENGTH_UNIT = "(?:m|meter)";
const ANGLE_UNIT = "(?:rad|radian)";
const SEPARATOR = String.raw`(?:\s+|\s*\*\s*)`;
const poseLiteral = new RegExp(
  String.raw`^\s*Pose2d\s*\(\s*(${NUMBER})${SEPARATOR}${LENGTH_UNIT}\s*,\s*(${NUMBER})${SEPARATOR}${LENGTH_UNIT}\s*,\s*(${NUMBER})${SEPARATOR}${ANGLE_UNIT}\s*\)\s*$`,
  "d"
);
const numberLiteral = new RegExp(String.raw`^${NUMBER}$`);
const poseHeading = new RegExp(
  String.raw`^(\s*Pose2d\s*\(\s*${NUMBER}${SEPARATOR}${LENGTH_UNIT}\s*,\s*${NUMBER}${SEPARATOR}${LENGTH_UNIT}\s*,\s*)${NUMBER}${SEPARATOR}${ANGLE_UNIT}(\s*\)\s*)$`
);
const poseTranslation = new RegExp(
  String.raw`^(\s*Pose2d\s*\(\s*)${NUMBER}${SEPARATOR}${LENGTH_UNIT}\s*,\s*${NUMBER}${SEPARATOR}${LENGTH_UNIT}(\s*,\s*${NUMBER}${SEPARATOR}${ANGLE_UNIT}\s*\)\s*)$`
);

export function literalWaypointComponents(
  expression: string
): { x: number; y: number; heading: number } | null {
  const match = poseLiteral.exec(expression);
  if (
    !match ||
    !match.slice(1).every((value) => Number.isFinite(Number(value)))
  ) {
    return null;
  }
  return {
    x: Number(match[1]),
    y: Number(match[2]),
    heading: Number(match[3])
  };
}

export function isLiteralWaypointPose(expression: string): boolean {
  return literalWaypointComponents(expression) !== null;
}

export function literalWaypointPose(
  x: number,
  y: number,
  heading: number
): string {
  return `Pose2d(${x} m, ${y} m, ${heading} rad)`;
}

export function parseWaypointNumber(source: string): number | null {
  const text = source.trim();
  const value = Number(text);
  return numberLiteral.test(text) && Number.isFinite(value) ? value : null;
}

export function replaceLiteralWaypointComponent(
  expression: string,
  component: "x" | "y" | "heading",
  value: number
): string | null {
  if (!isLiteralWaypointPose(expression) || !Number.isFinite(value)) {
    return null;
  }
  const match = poseLiteral.exec(expression);
  const index = component === "x" ? 1 : component === "y" ? 2 : 3;
  const range = match?.indices?.[index];
  if (!range) {
    return null;
  }
  return expression.slice(0, range[0]) + value + expression.slice(range[1]);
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
