import {
  ArrowCircleDown,
  Circle,
  CircleOutlined,
  NearMe,
  Room,
  Speed,
  StopCircle,
  Sync
} from "@mui/icons-material";
import { ToggleButton, ToggleButtonGroup, Tooltip } from "@mui/material";
import WaypointIcon from "../../assets/Waypoint";
import { ServerWaypointType } from "../field/ServerViewLayers";
import { ServerConstraintType } from "../field/ServerViewLayers";
import styles from "./ServerNavbar.module.css";

interface Props {
  waypointType: ServerWaypointType | null;
  constraintType: ServerConstraintType | null;
  markerTool: boolean;
  pending: boolean;
  connected: boolean;
  onWaypointTypeChange: (type: ServerWaypointType | null) => void;
  onConstraintTypeChange: (type: ServerConstraintType | null) => void;
  onMarkerToolChange: (selected: boolean) => void;
}

const waypointTools: {
  type: ServerWaypointType;
  label: string;
  icon: React.ReactNode;
}[] = [
  { type: "full", label: "Full Waypoint", icon: <WaypointIcon /> },
  { type: "translation", label: "Translation Waypoint", icon: <Circle /> },
  { type: "heading", label: "Heading Waypoint", icon: <NearMe /> },
  { type: "empty", label: "Empty Waypoint", icon: <CircleOutlined /> }
];

const constraintTools: {
  type: ServerConstraintType;
  label: string;
  icon: React.ReactNode;
}[] = [
  { type: "StopPoint", label: "Stop Point", icon: <StopCircle /> },
  { type: "PointAt", label: "Point At", icon: <NearMe /> },
  { type: "MaxLinearVelocity", label: "Max Linear Velocity", icon: <Speed /> },
  {
    type: "MaxLinearAcceleration",
    label: "Max Acceleration",
    icon: <Speed />
  },
  { type: "MaxAngularVelocity", label: "Max Angular Velocity", icon: <Sync /> },
  { type: "KeepInCircle", label: "Keep In Circle", icon: <ArrowCircleDown /> },
  { type: "Heading", label: "Heading Constraint", icon: <NearMe /> }
];

export default function ServerNavbar({
  waypointType,
  constraintType,
  markerTool,
  pending,
  connected,
  onWaypointTypeChange,
  onConstraintTypeChange,
  onMarkerToolChange
}: Props) {
  return (
    <div className={styles.navbar}>
      <ToggleButtonGroup
        exclusive
        size="small"
        value={markerTool || constraintType !== null ? null : waypointType}
        onChange={(_event, value: ServerWaypointType | null) => {
          onWaypointTypeChange(value);
        }}
      >
        {waypointTools.map((tool) => (
          <Tooltip key={tool.type} title={tool.label}>
            <ToggleButton
              value={tool.type}
              aria-label={tool.label}
              disabled={!connected || pending}
            >
              {tool.icon}
            </ToggleButton>
          </Tooltip>
        ))}
      </ToggleButtonGroup>
      <ToggleButtonGroup
        exclusive
        size="small"
        value={constraintType ?? ""}
        onChange={(_event, value: ServerConstraintType | "" | null) =>
          onConstraintTypeChange(value === "" ? null : value)
        }
      >
        {constraintTools.map((tool) => (
          <Tooltip key={tool.type} title={tool.label}>
            <ToggleButton
              value={tool.type}
              aria-label={tool.label}
              disabled={!connected || pending}
            >
              {tool.icon}
            </ToggleButton>
          </Tooltip>
        ))}
      </ToggleButtonGroup>
      <Tooltip title="Event Marker">
        <ToggleButton
          value="event-marker"
          size="small"
          aria-label="Event Marker"
          selected={markerTool}
          disabled={!connected || pending}
          onChange={() => onMarkerToolChange(!markerTool)}
        >
          <Room />
        </ToggleButton>
      </Tooltip>
    </div>
  );
}
