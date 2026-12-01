import { Alert, TextField, Typography } from "@mui/material";
import { useEffect, useState } from "react";
import type { RobotMetrics } from "@choreo/api";
import type { ProjectDocument, ServerRobotConfig } from "@choreo/document";
import { serverSession } from "../../document/ServerSessionStore";

interface Props {
  projectId: string;
  config: ServerRobotConfig;
  driveType: ProjectDocument["type"];
  disabled: boolean;
  onChange: (config: ServerRobotConfig) => void;
}

const physicalFields = [
  ["mass", "Mass"],
  ["inertia", "Moment of inertia"],
  ["radius", "Wheel radius"],
  ["cof", "Wheel coefficient of friction"],
  ["gearing", "Motor revolutions per wheel revolution"]
] as const;

const motorFields = [
  ["freeSpeed", "Motor free speed"],
  ["stallTorque", "Motor stall torque"],
  ["kT", "Motor torque constant"],
  ["kV", "Motor back-EMF constant"],
  ["supplyLimit", "Supply current limit"],
  ["statorLimit", "Stator current limit"]
] as const;

export default function ServerRobotConfigEditor({
  projectId,
  config,
  driveType,
  disabled,
  onChange
}: Props) {
  const { differential, swerve } = config.wheels;
  const [metrics, setMetrics] = useState<RobotMetrics | null>(null);
  const [metricsError, setMetricsError] = useState<string | null>(null);
  useEffect(() => {
    let active = true;
    setMetrics(null);
    setMetricsError(null);
    const timer = window.setTimeout(() => {
      void serverSession.getRobotMetrics(projectId, driveType, config).then(
        (result) => {
          if (active) {
            setMetrics(result);
          }
        },
        (error: unknown) => {
          if (active) {
            setMetricsError(
              error instanceof Error ? error.message : String(error)
            );
          }
        }
      );
    }, 200);
    return () => {
      active = false;
      window.clearTimeout(timer);
    };
  }, [projectId, driveType, config]);

  return (
    <>
      {physicalFields.map(([key, label]) => (
        <TextField
          key={key}
          label={label}
          value={config[key].exp}
          disabled={disabled}
          onChange={(event) =>
            onChange({
              ...config,
              [key]: { ...config[key], exp: event.target.value }
            })
          }
        />
      ))}
      <TextField
        label="Bumper polygon"
        value={config.bumpers.exp}
        disabled={disabled}
        onChange={(event) =>
          onChange({
            ...config,
            bumpers: { ...config.bumpers, exp: event.target.value }
          })
        }
      />
      {motorFields.map(([key, label]) => (
        <TextField
          key={key}
          label={label}
          value={config.motor[key].exp}
          disabled={disabled}
          onChange={(event) =>
            onChange({
              ...config,
              motor: {
                ...config.motor,
                [key]: { ...config.motor[key], exp: event.target.value }
              }
            })
          }
        />
      ))}
      {driveType === "Differential" && differential && (
        <TextField
          label="Trackwidth"
          value={differential.trackwidth.exp}
          disabled={disabled}
          onChange={(event) =>
            onChange({
              ...config,
              wheels: {
                ...config.wheels,
                differential: {
                  trackwidth: {
                    ...differential.trackwidth,
                    exp: event.target.value
                  }
                }
              }
            })
          }
        />
      )}
      {driveType === "Swerve" &&
        swerve?.modules.map((module, index) => (
          <TextField
            key={index}
            label={`Swerve module ${index + 1} position`}
            value={module.exp}
            disabled={disabled}
            onChange={(event) =>
              onChange({
                ...config,
                wheels: {
                  ...config.wheels,
                  swerve: {
                    modules: swerve.modules.map((item, i) =>
                      i === index ? { ...item, exp: event.target.value } : item
                    )
                  }
                }
              })
            }
          />
        ))}
      <section
        style={{ gridColumn: "1 / -1" }}
        aria-label="Theoretical robot metrics"
      >
        <Typography variant="h6">Theoretical</Typography>
        {metricsError ? (
          <Alert severity="warning">
            Robot metrics unavailable: {metricsError}
          </Alert>
        ) : metrics ? (
          <div
            style={{
              display: "grid",
              gridTemplateColumns: "repeat(3, minmax(0, 1fr))",
              gap: 8
            }}
          >
            {(
              [
                [
                  "Traction acceleration limit",
                  metrics.tractionAcceleration,
                  "m/s²"
                ],
                ["Motor acceleration limit", metrics.motorAcceleration, "m/s²"],
                ["Floor speed", metrics.floorSpeed, "m/s"],
                ["Floor acceleration", metrics.floorAcceleration, "m/s²"],
                ["Angular speed", metrics.angularSpeed, "rad/s"],
                ["Angular acceleration", metrics.angularAcceleration, "rad/s²"]
              ] as const
            ).map(([label, value, units]) => (
              <TextField
                key={label}
                label={label}
                value={`${value.toFixed(3)} ${units}`}
                slotProps={{ input: { readOnly: true } }}
              />
            ))}
          </div>
        ) : (
          <Typography>Calculating robot metrics...</Typography>
        )}
      </section>
    </>
  );
}
