import { useState } from "react";
import { createRoot } from "react-dom/client";
import type { ServerRobotConfig } from "@choreo/document";
import ServerRobotConfigEditor from "../../src/components/config/ServerRobotConfigEditor";

const length = { exp: "0.5 m", val: 0.5 };
const position = { exp: "Translation2d(0 m, 0 m)", val: { x: 0, y: 0 } };
const initialConfig: ServerRobotConfig = {
  mass: { exp: "50 kg", val: 50 },
  inertia: { exp: "5 kg*m^2", val: 5 },
  gearing: { exp: "6", val: 6 },
  radius: length,
  cof: { exp: "1", val: 1 },
  wheels: { swerve: { modules: [position, position, position, position] } },
  bumpers: {
    exp: "[Translation2d(0 m, 0 m), Translation2d(1 m, 0 m), Translation2d(0 m, 1 m)]",
    val: { vertices: [] }
  },
  motor: {
    freeSpeed: { exp: "6000 RPM", val: 0 },
    stallTorque: { exp: "2 N*m", val: 2 },
    kT: { exp: "0.02 N*m/A", val: 0.02 },
    kV: { exp: "0.02 V*s/rad", val: 0.02 },
    supplyLimit: { exp: "40 A", val: 40 },
    statorLimit: { exp: "60 A", val: 60 }
  }
};

function Fixture() {
  const [config, setConfig] = useState(initialConfig);
  return (
    <>
      <ServerRobotConfigEditor
        config={config}
        driveType="Swerve"
        disabled={false}
        onChange={setConfig}
      />
      <output aria-label="Robot configuration">{JSON.stringify(config)}</output>
    </>
  );
}

const root = document.getElementById("root");
if (!root) {
  throw new Error("Missing test root");
}
createRoot(root).render(<Fixture />);
