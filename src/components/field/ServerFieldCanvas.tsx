import * as d3 from "d3";
import { useEffect, useRef, useState } from "react";
import { FIELD_LENGTH, FIELD_WIDTH } from "./svg/fields/FieldDimensions";
import Field2026Url from "./svg/fields/FieldImage2026.svg?url";
import { attachFieldZoom } from "./svg/FieldZoom";
import FieldAxisLayer from "./svg/FieldAxisLayer";
import FieldBumperOutline from "./svg/FieldBumperOutline";
import FieldGridLayer from "./svg/FieldGridLayer";
import FieldPathLine from "./svg/FieldPathLine";
import FieldSampleLayer from "./svg/FieldSampleLayer";
import { ServerConstraintType, ServerViewLayers } from "./ServerViewLayers";
import type { ServerWaypoint as Waypoint } from "@choreo/document";
import {
  isLiteralWaypointPose,
  roundWaypointDragValue,
  replaceLiteralWaypointTranslation,
  replaceLiteralWaypointHeading
} from "../../util/WaypointDragEligibility";
import styles from "./ServerFieldCanvas.module.css";

interface Props {
  waypoints: Waypoint[];
  selectedWaypointId: string;
  bumperVertices: { x: number; y: number }[];
  robotPose?: { x: number; y: number; heading: number };
  samples: { x: number; y: number }[];
  visibleLayers: ServerViewLayers;
  constraintType: ServerConstraintType | null;
  onAddWaypoint: (x: number, y: number) => void;
  onSelectWaypoint: (waypointId: string) => void;
  onDragWaypoint: (
    waypointId: string,
    expression: string,
    originalExpression: string
  ) => Promise<void>;
  onAddConstraint: (
    type: ServerConstraintType,
    fromIndex: number,
    toIndex: number
  ) => void;
}

interface FieldPose {
  x: number;
  y: number;
  heading: number;
}

interface ActiveDrag {
  id: string;
  expression: string;
  mode: "position" | "heading";
  pointerId: number;
  pose: FieldPose;
  pointerStart: { x: number; y: number };
  candidateExpression: string;
}

export default function ServerFieldCanvas({
  waypoints,
  selectedWaypointId,
  bumperVertices,
  robotPose,
  samples,
  visibleLayers,
  constraintType,
  onAddWaypoint,
  onSelectWaypoint,
  onDragWaypoint,
  onAddConstraint
}: Props) {
  const svgRef = useRef<SVGSVGElement | null>(null);
  const frameRef = useRef<SVGGElement | null>(null);
  const activeDrag = useRef<ActiveDrag | null>(null);
  const [dragPreview, setDragPreview] = useState<{
    id: string;
    pose: FieldPose;
  } | null>(null);
  const [transform, setTransform] = useState<d3.ZoomTransform>(d3.zoomIdentity);
  const [constraintStartIndex, setConstraintStartIndex] = useState<
    number | null
  >(null);
  const waypointPoses = waypoints.map((waypoint) => {
    const pose = {
      ...waypoint.pose.val.translation,
      heading: waypoint.pose.val.rotation.radians
    } satisfies FieldPose;
    return dragPreview?.id === waypoint.uuid
      ? dragPreview.pose
      : pose;
  });
  const points = waypointPoses.map(({ x, y }) => ({ x, y }));
  const fieldMarkerSize = Math.min(
    bumperVertices.length > 0
      ? Math.max(...bumperVertices.map((point) => point.x)) -
          Math.min(...bumperVertices.map((point) => point.x))
      : 0,
    bumperVertices.length > 0
      ? Math.max(...bumperVertices.map((point) => point.y)) -
          Math.min(...bumperVertices.map((point) => point.y))
      : 0
  ) || 0.9;

  function pointerCoordinates(
    event: React.PointerEvent<SVGElement>
  ): { x: number; y: number } | null {
    const svg = svgRef.current;
    const matrix = frameRef.current?.getScreenCTM();
    if (!svg || !matrix) {
      return null;
    }
    const point = svg.createSVGPoint();
    point.x = event.clientX;
    point.y = event.clientY;
    return point.matrixTransform(matrix.inverse());
  }

  function beginDrag(
    event: React.PointerEvent<SVGElement>,
    drag: Omit<
      ActiveDrag,
      "pointerId" | "pointerStart" | "candidateExpression"
    >
  ) {
    if (event.button !== 0 || constraintType !== null) {
      return;
    }
    const pointer = pointerCoordinates(event);
    if (!pointer) {
      return;
    }
    event.stopPropagation();
    event.preventDefault();
    event.currentTarget.setPointerCapture(event.pointerId);
    activeDrag.current = {
      ...drag,
      pointerId: event.pointerId,
      pointerStart: pointer,
      candidateExpression: drag.expression
    };
    setDragPreview({ id: drag.id, pose: drag.pose });
  }

  function moveDrag(event: React.PointerEvent<SVGGElement>) {
    const drag = activeDrag.current;
    if (!drag || drag.pointerId !== event.pointerId) {
      return;
    }
    const pointer = pointerCoordinates(event);
    if (!pointer) {
      return;
    }
    if (drag.mode === "position") {
      const pose = {
        x: roundWaypointDragValue(
          Math.max(0, Math.min(FIELD_LENGTH, drag.pose.x + pointer.x - drag.pointerStart.x))
        ),
        y: roundWaypointDragValue(
          Math.max(0, Math.min(FIELD_WIDTH, drag.pose.y + pointer.y - drag.pointerStart.y))
        ),
        heading: drag.pose.heading
      };
      const expression = replaceLiteralWaypointTranslation(
        drag.expression,
        pose.x,
        pose.y
      );
      if (expression === null) {
        return;
      }
      drag.candidateExpression = expression;
      setDragPreview({
        id: drag.id,
        pose
      });
      return;
    }
    const startAngle = Math.atan2(
      drag.pointerStart.y - drag.pose.y,
      drag.pointerStart.x - drag.pose.x
    );
    const currentAngle = Math.atan2(
      pointer.y - drag.pose.y,
      pointer.x - drag.pose.x
    );
    const angleDelta = Math.atan2(
      Math.sin(currentAngle - startAngle),
      Math.cos(currentAngle - startAngle)
    );
    const pose = {
      ...drag.pose,
      heading: roundWaypointDragValue(drag.pose.heading + angleDelta)
    };
    const expression = replaceLiteralWaypointHeading(
      drag.expression,
      pose.heading
    );
    if (expression === null) {
      return;
    }
    drag.candidateExpression = expression;
    setDragPreview({
      id: drag.id,
      pose
    });
  }

  function endDrag(event: React.PointerEvent<SVGGElement>) {
    const drag = activeDrag.current;
    if (!drag || drag.pointerId !== event.pointerId) {
      return;
    }
    activeDrag.current = null;
    if (drag.candidateExpression === drag.expression) {
      setDragPreview(null);
      return;
    }
    const update = onDragWaypoint(
      drag.id,
      drag.candidateExpression,
      drag.expression
    );
    void update.finally(() => setDragPreview(null));
  }

  function cancelDrag(event: React.PointerEvent<SVGGElement>) {
    if (activeDrag.current?.pointerId === event.pointerId) {
      activeDrag.current = null;
      setDragPreview(null);
    }
  }

  useEffect(() => {
    setConstraintStartIndex(null);
  }, [constraintType]);

  useEffect(() => {
    if (!svgRef.current) {
      return;
    }
    return attachFieldZoom(svgRef.current, setTransform);
  }, []);

  return (
    <div
      aria-label="Trajectory field. Double-click to add a waypoint."
      className={styles.frame}
      onDoubleClick={(event) => {
        if (constraintType !== null) {
          return;
        }
        const svg = svgRef.current;
        const frame = frameRef.current;
        if (!svg || !frame) {
          return;
        }
        const point = svg.createSVGPoint();
        point.x = event.clientX;
        point.y = event.clientY;
        const coordinates = point.matrixTransform(
          frame.getScreenCTM()!.inverse()
        );
        const x = Math.max(0, Math.min(FIELD_LENGTH, coordinates.x));
        const y = Math.max(0, Math.min(FIELD_WIDTH, coordinates.y));
        onAddWaypoint(Number(x.toFixed(3)), Number(y.toFixed(3)));
      }}
    >
      <svg
        ref={svgRef}
        aria-hidden="true"
        className={styles.field}
        viewBox={`-0.5 ${0.5 - (FIELD_WIDTH + 1)} ${FIELD_LENGTH + 1} ${FIELD_WIDTH + 1}`}
      >
        <g
          ref={frameRef}
          transform={`matrix(${transform.k} 0 0 ${-transform.k} ${transform.x} ${transform.y})`}
          onPointerMove={moveDrag}
          onPointerUp={endDrag}
          onPointerCancel={cancelDrag}
        >
          <FieldAxisLayer />
          {visibleLayers.field && (
            <image
              href={Field2026Url}
              x={-0.5}
              y={-0.5}
              width={FIELD_LENGTH + 1}
              height={FIELD_WIDTH + 1}
              pointerEvents="none"
            />
          )}
          {visibleLayers.grid && <FieldGridLayer />}
          {visibleLayers.trajectory && (
            <FieldPathLine points={samples} stroke="var(--select-yellow)" />
          )}
          {visibleLayers.samples && <FieldSampleLayer points={samples} />}
          {visibleLayers.waypoints && (
            <>
              <FieldPathLine points={points} />
              {waypoints.map((waypoint, index) => {
                const waypointPose = waypointPoses[index];
                const isLiteralPose = isLiteralWaypointPose(waypoint.pose.exp);
                const activePreview =
                  dragPreview?.id === waypoint.uuid ? dragPreview : null;
                const pose =
                  activePreview
                    ? activePreview.pose
                    : waypointPose;
                const { x, y, heading } = pose;
                const xCoordinates = bumperVertices.map((point) => point.x);
                const yCoordinates = bumperVertices.map((point) => point.y);
                const bumperLength =
                  xCoordinates.length > 0
                    ? Math.max(...xCoordinates) - Math.min(...xCoordinates)
                    : 0;
                const bumperWidth =
                  yCoordinates.length > 0
                    ? Math.max(...yCoordinates) - Math.min(...yCoordinates)
                    : 0;
                const markerSize =
                  Math.min(bumperLength, bumperWidth) || fieldMarkerSize;
                const headingSideLength =
                  yCoordinates.length > 0
                    ? 2 * 0.1 * Math.sqrt(Math.PI / Math.sqrt(3)) * markerSize
                    : 0.269 * markerSize;
                const frontX =
                  xCoordinates.length > 0
                    ? Math.max(...xCoordinates)
                    : markerSize / 2;
                const headingHeight = (Math.sqrt(3) / 2) * headingSideLength;

                const markerColor =
                  waypoint.uuid === selectedWaypointId
                    ? "var(--select-yellow)"
                    : waypoints.length >= 2 && index === 0
                      ? "green"
                      : waypoints.length >= 2 && index === waypoints.length - 1
                        ? "red"
                        : "var(--accent-purple)";
                const outlineColor =
                  waypoint.uuid === selectedWaypointId
                    ? "var(--select-yellow)"
                    : "var(--accent-purple)";
                return (
                  <g key={waypoint.uuid}>
                    <g
                      transform={`translate(${x} ${y}) rotate(${(heading * 180) / Math.PI})`}
                      onPointerDownCapture={(event) => {
                        if (event.button === 0 && constraintType === null) {
                          onSelectWaypoint(waypoint.uuid);
                        }
                      }}
                      onDoubleClick={(event) => event.stopPropagation()}
                    >
                      {bumperVertices.length > 2 && (
                        <FieldBumperOutline
                          points={bumperVertices}
                          strokeColor={outlineColor}
                          strokeWidth={2}
                        />
                      )}
                      <polygon
                        transform={`translate(${frontX}, 0)`}
                        fill={outlineColor}
                        stroke="black"
                        strokeWidth={0.03}
                        data-waypoint-handle="heading"
                        style={{
                          cursor:
                            isLiteralPose && waypoint.fixHeading && constraintType === null
                              ? "crosshair"
                              : "default",
                          touchAction: "none"
                        }}
                        onPointerDown={(event) => {
                          if (isLiteralPose && waypoint.fixHeading) {
                            beginDrag(event, {
                              id: waypoint.uuid,
                              expression: waypoint.pose.exp,
                              mode: "heading",
                              pose: waypointPose
                            });
                          }
                        }}
                        points={
                          `${-headingHeight / 2},${headingSideLength / 2} ` +
                          `${-headingHeight / 2},${-headingSideLength / 2} ` +
                          `${headingHeight / 2},0`
                        }
                      />
                      <circle
                        r={markerSize * 0.15 || 0.14}
                        fill={markerColor}
                        stroke="black"
                        strokeWidth={0.03}
                        data-waypoint-handle="translation"
                        style={{
                          cursor:
                            isLiteralPose && waypoint.fixTranslation && constraintType === null
                              ? "move"
                              : "default",
                          touchAction: "none"
                        }}
                        onPointerDown={(event) => {
                          if (isLiteralPose && waypoint.fixTranslation) {
                            beginDrag(event, {
                              id: waypoint.uuid,
                              expression: waypoint.pose.exp,
                              mode: "position",
                              pose: waypointPose
                            });
                          }
                        }}
                      />
                    </g>
                  </g>
                );
              })}
            </>
          )}
          {constraintType !== null &&
            waypoints.map((waypoint, index) => {
              const { x, y } = waypoint.pose.val.translation;
              const selected = index === constraintStartIndex;
              return (
                <circle
                  key={`constraint-target-${waypoint.uuid}`}
                  cx={x}
                  cy={y}
                  r={0.24}
                  fill={selected ? "var(--darker-purple)" : "black"}
                  fillOpacity={selected ? 0.3 : 0.12}
                  stroke={selected ? "var(--select-yellow)" : "white"}
                  strokeWidth={0.035}
                  onClick={(event) => {
                    event.stopPropagation();
                    if (constraintStartIndex === null) {
                      setConstraintStartIndex(index);
                      return;
                    }
                    onAddConstraint(
                      constraintType,
                      Math.min(constraintStartIndex, index),
                      Math.max(constraintStartIndex, index)
                    );
                    setConstraintStartIndex(null);
                  }}
                />
              );
            })}
          {robotPose && bumperVertices.length > 2 && (
            <g
              transform={`translate(${robotPose.x} ${robotPose.y}) rotate(${(robotPose.heading * 180) / Math.PI})`}
            >
              <FieldBumperOutline
                points={bumperVertices}
                strokeColor="var(--select-yellow)"
                strokeWidth={2}
              />
            </g>
          )}
        </g>
      </svg>
    </div>
  );
}
