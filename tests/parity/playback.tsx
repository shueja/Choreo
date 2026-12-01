import { useState } from "react";
import { createRoot } from "react-dom/client";
import type { ServerTrajectorySample } from "@choreo/document";
import ServerPathAnimationPanel from "../../src/components/field/ServerPathAnimationPanel";

const duration = 10;
const makeSample = (time: number): ServerTrajectorySample => ({
  time,
  pose: { translation: { x: 0, y: 0 }, rotation: { radians: 0 } },
  velocity: { vx: 0, vy: 0, omega: 0 },
  acceleration: { ax: 0, ay: 0, alpha: 0 }
});
const samples = [makeSample(0), makeSample(duration)];

function Fixture() {
  const [timestamp, setTimestamp] = useState(0);
  return (
    <>
      <label>
        Expression
        <input aria-label="Expression" />
      </label>
      <ServerPathAnimationPanel
        samples={samples}
        waypointTimes={[]}
        waypoints={[]}
        markers={[]}
        selectedMarkerId=""
        timestamp={timestamp}
        onChange={setTimestamp}
      />
    </>
  );
}

createRoot(document.getElementById("root")!).render(<Fixture />);
