import Pause from "@mui/icons-material/Pause";
import PlayArrow from "@mui/icons-material/PlayArrow";
import Circle from "@mui/icons-material/Circle";
import Room from "@mui/icons-material/Room";
import { IconButton, Slider, Tooltip } from "@mui/material";
import hotkeys from "hotkeys-js";
import { useEffect, useRef, useState } from "react";
import type {
  ServerTrajectorySample as TrajectorySample,
  ServerWaypoint
} from "@choreo/document";
import WaypointIcon from "../../assets/Waypoint";
import styles from "./ServerPathAnimationPanel.module.css";

interface Props {
  samples: TrajectorySample[];
  waypointTimes: number[];
  waypoints: ServerWaypoint[];
  markers: { uuid: string; name: string; time: number }[];
  selectedMarkerId: string;
  timestamp: number;
  onChange: (timestamp: number) => void;
}

export default function ServerPathAnimationPanel({
  samples,
  waypointTimes,
  waypoints,
  markers,
  selectedMarkerId,
  timestamp,
  onChange
}: Props) {
  const [playing, setPlaying] = useState(false);
  const timestampRef = useRef(timestamp);
  const onChangeRef = useRef(onChange);
  const duration = samples.at(-1)?.time ?? 0;
  const canPlay = samples.length >= 2 && duration > 0;
  const marks = [
    ...waypoints.flatMap((waypoint, index) => {
      const time = waypointTimes[index];
      if (
        (!waypoint.fixHeading && !waypoint.fixTranslation) ||
        !Number.isFinite(time) ||
        time < 0 ||
        time > duration
      ) {
        return [];
      }
      const color =
        index === 0
          ? "green"
          : index === waypoints.length - 1
            ? "red"
            : "white";
      return [
        {
          value: time,
          label: (
            <Tooltip key={waypoint.uuid} title={`Waypoint ${index + 1}`}>
              <span data-slider-waypoint={waypoint.uuid}>
                {waypoint.fixHeading ? (
                  <WaypointIcon htmlColor={color} />
                ) : (
                  <Circle htmlColor={color} />
                )}
              </span>
            </Tooltip>
          )
        }
      ];
    }),
    ...markers.flatMap((marker) => {
      if (
        !Number.isFinite(marker.time) ||
        marker.time < 0 ||
        marker.time > duration
      ) {
        return [];
      }
      return [
        {
          value: marker.time,
          label: (
            <Tooltip key={marker.uuid} title={marker.name}>
              <span data-slider-marker={marker.uuid}>
                <Room
                  htmlColor={
                    marker.uuid === selectedMarkerId
                      ? "var(--select-yellow)"
                      : "white"
                  }
                />
              </span>
            </Tooltip>
          )
        }
      ];
    })
  ];

  useEffect(() => {
    timestampRef.current = timestamp;
  }, [timestamp]);

  useEffect(() => {
    onChangeRef.current = onChange;
  }, [onChange]);

  function togglePlayback() {
    if (!canPlay) {
      return;
    }
    if (!playing && timestampRef.current >= duration) {
      timestampRef.current = 0;
      onChangeRef.current(0);
    }
    setPlaying(!playing);
  }

  useEffect(() => {
    const shortcuts = [
      "space",
      "shift+space",
      "ctrl+space",
      "alt+space",
      "command+space",
      "ctrl+shift+space",
      "alt+shift+space",
      "command+shift+space",
      "ctrl+alt+space",
      "ctrl+command+space",
      "alt+command+space",
      "ctrl+alt+shift+space",
      "ctrl+command+shift+space",
      "alt+command+shift+space",
      "ctrl+alt+command+space",
      "ctrl+alt+command+shift+space"
    ].join(",");
    function handlePlayback(event: KeyboardEvent) {
      if (event.repeat || !canPlay) {
        return;
      }
      const target = event.target;
      if (
        target instanceof HTMLElement &&
        target.closest(
          "input, textarea, select, button, [contenteditable='true'], [role='slider']"
        )
      ) {
        return;
      }
      event.preventDefault();
      togglePlayback();
    }
    hotkeys(shortcuts, handlePlayback);
    return () => hotkeys.unbind(shortcuts, "all", handlePlayback);
  }, [playing, canPlay, duration]);

  useEffect(() => {
    if (!playing || samples.length < 2 || duration <= 0) {
      return;
    }

    let frame = 0;
    const startTime = performance.now() - timestampRef.current * 1000;
    const tick = (now: number) => {
      const next = ((now - startTime) / 1000) % duration;
      onChangeRef.current(next);
      frame = requestAnimationFrame(tick);
    };
    frame = requestAnimationFrame(tick);
    return () => cancelAnimationFrame(frame);
  }, [playing, duration, samples.length]);

  return (
    <div className={styles.panel}>
      <Tooltip title={playing ? "Pause path animation" : "Play path animation"}>
        <span>
          <IconButton
            aria-label={
              playing ? "Pause path animation" : "Play path animation"
            }
            size="small"
            disabled={!canPlay}
            onClick={togglePlayback}
          >
            {playing ? (
              <Pause fontSize="small" />
            ) : (
              <PlayArrow fontSize="small" />
            )}
          </IconButton>
        </span>
      </Tooltip>
      <Slider
        aria-label="Path animation time"
        min={0}
        max={Math.max(duration, 0.01)}
        step={0.01}
        value={Math.min(timestamp, duration)}
        marks={marks}
        sx={{
          ".MuiSlider-mark": { display: "none" },
          ".MuiSlider-markLabel": {
            top: "unset",
            transform: "translateX(-50%) translateY(-10px)"
          }
        }}
        disabled={!canPlay}
        onChange={(_event, value) => {
          setPlaying(false);
          onChange(typeof value === "number" ? value : value[0]);
        }}
      />
      <span className={styles.time}>
        {timestamp.toFixed(2)} / {duration.toFixed(2)} s
      </span>
    </div>
  );
}
