import {
  Grid4x4,
  AspectRatio,
  Cancel,
  Flip,
  FilterCenterFocus,
  Gradient,
  Route,
  ScatterPlot,
  SquareOutlined,
  Visibility,
  ZoomIn,
  ZoomOut
} from "@mui/icons-material";
import {
  Checkbox,
  IconButton,
  Menu,
  MenuItem,
  Slider,
  Tooltip
} from "@mui/material";
import hotkeys from "hotkeys-js";
import { useEffect, useState } from "react";
import WaypointIcon from "../../assets/Waypoint";
import { ServerViewLayers } from "./ServerViewLayers";
import { waypointZoom } from "./svg/FieldZoom";
import type { ServerPathGradient } from "./svg/ServerGeneratedPath";
import { PathGradients } from "../config/robotconfig/PathGradient";
import styles from "./ServerFieldControls.module.css";

interface Props {
  visibleLayers: ServerViewLayers;
  waypoints: { x: number; y: number }[];
  pending: boolean;
  connected: boolean;
  generating: boolean;
  focusRange: [number, number];
  onFocusRangeChange: (range: [number, number]) => void;
  pathGradient: ServerPathGradient;
  onPathGradientChange: (gradient: ServerPathGradient) => void;
  onToggleLayer: (layer: keyof ServerViewLayers) => void;
  onGenerate: () => void;
  onCancelGeneration: () => void;
}

function zoomToFit(waypoints: { x: number; y: number }[]) {
  const detail = waypointZoom(waypoints);
  if (detail) {
    window.dispatchEvent(new CustomEvent("center", { detail }));
  }
}

export default function ServerFieldControls({
  visibleLayers,
  waypoints,
  pending,
  connected,
  generating,
  focusRange,
  onFocusRangeChange,
  pathGradient,
  onPathGradientChange,
  onToggleLayer,
  onGenerate,
  onCancelGeneration
}: Props) {
  const [viewAnchor, setViewAnchor] = useState<HTMLElement | null>(null);
  const [gradientAnchor, setGradientAnchor] = useState<HTMLElement | null>(
    null
  );
  useEffect(() => {
    const zoomIn =
      "ctrl+=,command+=,ctrl+shift+=,command+shift+=,ctrl+command+=,ctrl+command+shift+=";
    const zoomOut =
      "ctrl+-,command+-,ctrl+shift+-,command+shift+-,ctrl+command+-,ctrl+command+shift+-";
    const fit = "ctrl+0,command+0,ctrl+command+0";
    function shouldHandle(event: KeyboardEvent) {
      if (event.repeat) {
        return false;
      }
      if (
        event.target instanceof HTMLElement &&
        event.target.closest(
          "input, textarea, select, [contenteditable='true']"
        )
      ) {
        return false;
      }
      return true;
    }
    function handleZoomIn(event: KeyboardEvent) {
      if (!shouldHandle(event)) {
        return;
      }
      event.preventDefault();
      window.dispatchEvent(new Event("zoomIn"));
    }
    function handleZoomOut(event: KeyboardEvent) {
      if (!shouldHandle(event)) {
        return;
      }
      event.preventDefault();
      window.dispatchEvent(new Event("zoomOut"));
    }
    function handleFit(event: KeyboardEvent) {
      if (!shouldHandle(event)) {
        return;
      }
      event.preventDefault();
      zoomToFit(waypoints);
    }
    hotkeys(zoomIn, handleZoomIn);
    hotkeys(zoomOut, handleZoomOut);
    hotkeys(fit, handleFit);
    return () => {
      hotkeys.unbind(zoomIn, "all", handleZoomIn);
      hotkeys.unbind(zoomOut, "all", handleZoomOut);
      hotkeys.unbind(fit, "all", handleFit);
    };
  }, [waypoints]);
  const viewItems: {
    key: keyof ServerViewLayers;
    label: string;
    icon: React.ReactNode;
  }[] = [
    { key: "field", label: "Field", icon: <SquareOutlined /> },
    { key: "grid", label: "Grid", icon: <Grid4x4 /> },
    { key: "trajectory", label: "Trajectory", icon: <Route /> },
    { key: "samples", label: "Samples", icon: <ScatterPlot /> },
    { key: "waypoints", label: "Waypoints", icon: <WaypointIcon /> },
    { key: "flippedTrajectory", label: "Flipped Trajectory", icon: <Flip /> },
    { key: "focus", label: "Focus", icon: <FilterCenterFocus /> }
  ];

  return (
    <div className={styles.controls}>
      <div className={styles.viewOptions}>
        <Tooltip title="Zoom to fit trajectory">
          <span>
            <IconButton
              aria-label="Zoom to fit trajectory"
              disabled={waypoints.length === 0}
              onClick={() => zoomToFit(waypoints)}
            >
              <AspectRatio />
            </IconButton>
          </span>
        </Tooltip>
        <Tooltip title="Zoom out">
          <IconButton
            aria-label="Zoom out"
            onClick={() => window.dispatchEvent(new Event("zoomOut"))}
          >
            <ZoomOut />
          </IconButton>
        </Tooltip>
        <Tooltip title="Zoom in">
          <IconButton
            aria-label="Zoom in"
            onClick={() => window.dispatchEvent(new Event("zoomIn"))}
          >
            <ZoomIn />
          </IconButton>
        </Tooltip>
        <Tooltip title="View layers">
          <IconButton
            aria-label="View layers"
            onClick={(event) => setViewAnchor(event.currentTarget)}
          >
            <Visibility />
          </IconButton>
        </Tooltip>
        <Tooltip title="Path gradients">
          <IconButton
            aria-label="Path gradients"
            onClick={(event) => setGradientAnchor(event.currentTarget)}
          >
            <Gradient />
          </IconButton>
        </Tooltip>
        <Menu
          anchorEl={gradientAnchor}
          open={gradientAnchor !== null}
          onClose={() => setGradientAnchor(null)}
        >
          {Object.values(PathGradients).map((option) => (
            <MenuItem
              key={option.name}
              selected={pathGradient === option.name}
              onClick={() => {
                onPathGradientChange(option.name);
                setGradientAnchor(null);
              }}
            >
              {option.localizedDescription}
            </MenuItem>
          ))}
        </Menu>
        <Menu
          anchorEl={viewAnchor}
          open={viewAnchor !== null}
          onClose={() => setViewAnchor(null)}
        >
          {viewItems.map((item) => (
            <MenuItem key={item.key} onClick={() => onToggleLayer(item.key)}>
              <Checkbox checked={visibleLayers[item.key]} size="small" />
              <span className={styles.viewIcon}>{item.icon}</span>
              {item.label}
            </MenuItem>
          ))}
        </Menu>
      </div>
      {visibleLayers.focus && waypoints.length >= 2 && (
        <div className={styles.focusRange}>
          <Slider
            min={0}
            max={waypoints.length - 1}
            step={null}
            marks={waypoints.map((_, index) => ({
              value: index,
              label: index + 1
            }))}
            value={focusRange}
            getAriaLabel={(index) =>
              index === 0 ? "First visible waypoint" : "Last visible waypoint"
            }
            onChange={(_, value) => {
              if (Array.isArray(value)) {
                onFocusRangeChange([value[0], value[1]]);
              }
            }}
          />
        </div>
      )}
      <Tooltip title={generating ? "Cancel generation" : "Generate trajectory"}>
        <span className={styles.generate}>
          <IconButton
            aria-label={
              generating ? "Cancel generation" : "Generate trajectory"
            }
            color={generating ? "error" : "primary"}
            disabled={!connected || (pending && !generating)}
            onClick={generating ? onCancelGeneration : onGenerate}
          >
            {generating ? <Cancel /> : <Route />}
          </IconButton>
        </span>
      </Tooltip>
    </div>
  );
}
