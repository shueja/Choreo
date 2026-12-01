import type {
  ServerRobotConfig,
  ServerTrajectorySample,
  SwerveSample
} from "@choreo/document";
import { PathGradients } from "../../config/robotconfig/PathGradient";
import { wheelMaxVelocity } from "../../../util/MathUtil";
import FieldPathLine from "./FieldPathLine";

export type ServerPathGradient = keyof typeof PathGradients;

interface Props {
  samples: ServerTrajectorySample[];
  splits: number[];
  robotConfig: ServerRobotConfig;
  gradient: ServerPathGradient;
}

export default function ServerGeneratedPath({
  samples,
  splits,
  robotConfig,
  gradient
}: Props) {
  const points = samples.map((sample) => sample.pose.translation);
  if (gradient === "None") {
    return <FieldPathLine points={points} stroke="var(--select-yellow)" />;
  }
  const gradientSamples: SwerveSample[] = samples.map((sample) => ({
    t: sample.time,
    x: sample.pose.translation.x,
    y: sample.pose.translation.y,
    heading: sample.pose.rotation.radians,
    ...sample.velocity,
    ...sample.acceleration
  }));
  const documentModel = {
    robotConfig: {
      wheelMaxVelocity: wheelMaxVelocity(
        robotConfig.motor.freeSpeed.val,
        robotConfig.gearing.val
      ),
      radius: { value: robotConfig.radius.val }
    }
  };
  return (
    <g pointerEvents="none">
      {gradientSamples.slice(0, -1).map((current, index) => {
        let section = 0;
        for (const start of splits) {
          if (start === 0) {
            continue;
          }
          if (start > index) {
            break;
          }
          section++;
        }
        const next = gradientSamples[index + 1];
        const color = PathGradients[gradient].function({
          samples: gradientSamples,
          index,
          section,
          documentModel
        });
        return (
          <line
            key={index}
            data-generated-segment={index}
            x1={current.x}
            y1={current.y}
            x2={next.x}
            y2={next.y}
            strokeWidth={0.05}
            stroke={color}
          />
        );
      })}
    </g>
  );
}
