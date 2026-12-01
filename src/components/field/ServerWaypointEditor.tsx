import {
  Calculate,
  Circle,
  CircleOutlined,
  DeleteOutline,
  NearMe
} from "@mui/icons-material";
import {
  Autocomplete,
  Button,
  IconButton,
  TextField,
  ToggleButton,
  ToggleButtonGroup,
  Tooltip,
  createFilterOptions
} from "@mui/material";
import { useEffect, useId, useRef, useState } from "react";
import { toast } from "react-toastify";
import WaypointIcon from "../../assets/Waypoint";
import ServerBooleanInput from "../input/ServerBooleanInput";
import ServerExpressionInput from "../input/ServerExpressionInput";
import ServerNumberInput from "../input/ServerNumberInput";
import InputStyles from "../input/InputList.module.css";
import type {
  ServerVariable,
  ServerWaypoint as Waypoint
} from "@choreo/document";
import { isIdentifier } from "../sidebar/ServerVariablesPanel";
import {
  literalWaypointComponents,
  literalWaypointPose,
  parseWaypointNumber,
  replaceLiteralWaypointComponent
} from "../../util/WaypointDragEligibility";
import styles from "./ServerWaypointEditor.module.css";
import PanelStyles from "../config/WaypointConfigPanel.module.css";

interface Props {
  index: number;
  isLast: boolean;
  waypoint: Waypoint;
  disabled: boolean;
  variables: Record<string, ServerVariable>;
  onCreatePoseVariable: (name: string) => void;
  onOptionsChange: (
    options: Partial<
      Pick<
        Waypoint,
        | "intervals"
        | "split"
        | "fixTranslation"
        | "fixHeading"
        | "overrideIntervals"
      >
    >
  ) => void;
  onSave: (pose: Waypoint["pose"]) => void | Promise<boolean>;
  onDelete: () => void;
}

interface PoseOption {
  name: string;
  label: string;
  create: boolean;
}

const filterPoseOptions = createFilterOptions<PoseOption>();

function waypointType(waypoint: Waypoint): string {
  if (waypoint.fixTranslation && waypoint.fixHeading) {
    return "full";
  }
  if (waypoint.fixTranslation) {
    return "translation";
  }
  if (waypoint.fixHeading) {
    return "heading";
  }
  return "empty";
}

interface CoordinateInputProps {
  label: string;
  unit: string;
  value: number;
  enabled: boolean;
  onChange: (value: number) => void;
}

function CoordinateInput({
  label,
  unit,
  value,
  enabled,
  onChange
}: CoordinateInputProps) {
  const [text, setText] = useState(String(value));
  const [invalid, setInvalid] = useState(false);
  const [focused, setFocused] = useState(false);
  const skipBlurCommit = useRef(false);
  const errorId = useId();

  useEffect(() => {
    setText(String(value));
    setInvalid(false);
  }, [value]);

  return (
    <label className={styles.coordinate}>
      <span
        className={`${InputStyles.Title} ${enabled ? "" : InputStyles.Disabled}`}
      >
        {label} ({unit})
      </span>
      <input
        aria-label={`${label} (${unit})`}
        aria-invalid={invalid}
        aria-describedby={invalid ? errorId : undefined}
        className={`${InputStyles.Number} ${InputStyles.ExpressionInput} ${InputStyles.ShowWhenDisabled} ${invalid ? InputStyles.Invalid : ""}`}
        type="text"
        inputMode="decimal"
        disabled={!enabled}
        value={
          focused || invalid ? text : String(Number(value.toPrecision(12)))
        }
        onFocus={() => {
          setFocused(true);
          if (!invalid) {
            setText(String(value));
          }
        }}
        onChange={(event) => {
          setText(event.target.value);
          setInvalid(false);
        }}
        onBlur={() => {
          setFocused(false);
          if (skipBlurCommit.current) {
            skipBlurCommit.current = false;
            return;
          }
          const next = parseWaypointNumber(text);
          if (next === null) {
            setInvalid(true);
          } else if (next !== value) {
            onChange(next);
          }
        }}
        onKeyDown={(event) => {
          if (event.key === "Enter") {
            event.currentTarget.blur();
          }
          if (event.key === "Escape") {
            skipBlurCommit.current = true;
            setText(String(value));
            setInvalid(false);
            event.currentTarget.blur();
          }
        }}
      />
      {invalid && (
        <span id={errorId} className={styles.coordinateError}>
          Enter a finite number.
        </span>
      )}
    </label>
  );
}

export default function ServerWaypointEditor({
  index,
  isLast,
  waypoint,
  disabled,
  variables,
  onCreatePoseVariable,
  onOptionsChange,
  onSave,
  onDelete
}: Props) {
  const literalPose = literalWaypointComponents(waypoint.pose.exp);
  const isLiteralPose = literalPose !== null;
  const [showExpression, setShowExpression] = useState(!isLiteralPose);
  const [poseInput, setPoseInput] = useState("");
  const [poseError, setPoseError] = useState<string | null>(null);
  const { x, y } = waypoint.pose.val.translation;
  const heading = waypoint.pose.val.rotation.radians;
  const canConvert =
    Number.isFinite(x) && Number.isFinite(y) && Number.isFinite(heading);
  const poseOptions = Object.values(variables)
    .filter((variable) => variable.type === "Pose2d")
    .map((variable) => {
      const name = variable.namespacePath
        ? `${variable.namespacePath}.${variable.name}`
        : variable.name;
      return { name, label: name, create: false };
    })
    .sort((left, right) => left.name.localeCompare(right.name));

  useEffect(() => {
    if (!isLiteralPose) {
      setShowExpression(true);
    }
  }, [isLiteralPose]);

  function setCoordinate(component: "x" | "y" | "heading", value: number) {
    const exp = replaceLiteralWaypointComponent(
      waypoint.pose.exp,
      component,
      value
    );
    if (exp === null) {
      toast.error("Could not update the waypoint coordinate.");
      return;
    }
    onSave({ ...waypoint.pose, exp });
  }

  return (
    <div
      className={PanelStyles.WaypointPanel}
      style={{
        position: "static",
        width: "100%",
        minWidth: 0,
        boxSizing: "border-box",
        padding: 0,
        borderRadius: 0
      }}
      aria-label={`Waypoint ${index + 1} settings`}
    >
      <div className={styles.coordinates}>
        <CoordinateInput
          label="X"
          unit="m"
          value={literalPose?.x ?? x}
          enabled={!disabled && isLiteralPose}
          onChange={(value) => setCoordinate("x", value)}
        />
        <CoordinateInput
          label="Y"
          unit="m"
          value={literalPose?.y ?? y}
          enabled={!disabled && isLiteralPose}
          onChange={(value) => setCoordinate("y", value)}
        />
        <CoordinateInput
          label="Heading"
          unit="rad"
          value={literalPose?.heading ?? heading}
          enabled={!disabled && isLiteralPose}
          onChange={(value) => setCoordinate("heading", value)}
        />
      </div>
      <Button
        size="small"
        aria-expanded={showExpression}
        onClick={() => setShowExpression(!showExpression)}
      >
        {showExpression ? "Hide pose expression" : "Show pose expression"}
      </Button>
      {showExpression && (
        <div className={`${InputStyles.InputList} ${InputStyles.Expression}`}>
          <ServerExpressionInput
            title="Pose"
            titleTooltip="Pose2d expression for the waypoint position and heading"
            value={waypoint.pose}
            enabled={!disabled}
            onCommit={onSave}
          />
        </div>
      )}
      <Autocomplete
        size="small"
        disabled={disabled}
        options={poseOptions}
        value={null}
        inputValue={poseInput}
        onInputChange={(_event, value) => {
          setPoseInput(value);
          setPoseError(null);
        }}
        getOptionLabel={(option) => option.label}
        filterOptions={(options, params) => {
          const filtered = filterPoseOptions(options, params);
          const name = params.inputValue.trim();
          if (name && !options.some((option) => option.name === name)) {
            filtered.push({
              name,
              label: `Add this pose as "${name}"`,
              create: true
            });
          }
          return filtered;
        }}
        onChange={(_event, option) => {
          if (!option) {
            return;
          }
          if (option.create) {
            if (!isIdentifier(option.name)) {
              setPoseError("Enter a valid variable name.");
              return;
            }
            if (
              Object.values(variables).some(
                (variable) =>
                  variable.namespacePath === "" && variable.name === option.name
              )
            ) {
              setPoseError("A variable with that name already exists.");
              return;
            }
            onCreatePoseVariable(option.name);
          } else {
            void onSave({ ...waypoint.pose, exp: option.name });
          }
          setPoseInput("");
        }}
        renderInput={(params) => (
          <TextField
            {...params}
            label="Pose variable"
            variant="standard"
            error={poseError !== null}
            helperText={poseError}
          />
        )}
      />
      {!isLiteralPose && (
        <p className={styles.dragHint}>
          X, Y, and heading are read-only for pose expressions. To edit them,
          use the button to replace the expression with evaluated values.{" "}
          Dragging is unavailable for pose expressions unless all values are
          literals in meters and radians.
        </p>
      )}
      <div className={styles.controls}>
        <div className={InputStyles.InputList}>
          <ServerNumberInput
            title="Samples"
            titleTooltip="Override the number of samples between this and next waypoint"
            value={waypoint.intervals}
            enabled={waypoint.overrideIntervals && !isLast && !disabled}
            showNumberWhenDisabled={!isLast}
            showCheckbox={!isLast}
            checkboxEnabled={!disabled}
            maxWidthCharacters={4}
            roundingPrecision={0}
            onChange={(intervals) => onOptionsChange({ intervals })}
            onEnable={(overrideIntervals) =>
              onOptionsChange({ overrideIntervals })
            }
          />
          <ServerBooleanInput
            title="Split"
            titleTooltip="Split trajectory at this point. Does not force stopping."
            value={waypoint.split}
            enabled={!disabled}
            onChange={(split) => onOptionsChange({ split })}
          />
        </div>
        <ToggleButtonGroup
          exclusive
          size="small"
          value={waypointType(waypoint)}
          onChange={(_event, value: string | null) => {
            if (value === null) {
              return;
            }
            onOptionsChange({
              fixTranslation: value === "full" || value === "translation",
              fixHeading: value === "full" || value === "heading"
            });
          }}
        >
          <Tooltip title="Pose Waypoint">
            <ToggleButton
              value="full"
              aria-label="Full waypoint"
              disabled={disabled}
            >
              <WaypointIcon />
            </ToggleButton>
          </Tooltip>
          <Tooltip title="Translation Waypoint">
            <ToggleButton
              value="translation"
              aria-label="Translation waypoint"
              disabled={disabled}
            >
              <Circle />
            </ToggleButton>
          </Tooltip>
          <Tooltip title="Heading Waypoint">
            <ToggleButton
              value="heading"
              aria-label="Heading waypoint"
              disabled={disabled}
            >
              <NearMe />
            </ToggleButton>
          </Tooltip>
          <Tooltip title="Empty Waypoint">
            <ToggleButton
              value="empty"
              aria-label="Empty waypoint"
              disabled={disabled}
            >
              <CircleOutlined />
            </ToggleButton>
          </Tooltip>
        </ToggleButtonGroup>
        <div className={styles.indexBadge}>{index + 1}</div>
        <Tooltip title="Replace pose expression with evaluated values">
          <span>
            <IconButton
              aria-label="Replace pose expression with evaluated values"
              disabled={disabled || !canConvert}
              size="small"
              onClick={() =>
                onSave({
                  ...waypoint.pose,
                  exp: literalWaypointPose(x, y, heading)
                })
              }
            >
              <Calculate />
            </IconButton>
          </span>
        </Tooltip>
        <Tooltip title="Delete waypoint">
          <span>
            <IconButton
              aria-label={`Delete waypoint ${index + 1}`}
              disabled={disabled}
              size="small"
              onClick={onDelete}
            >
              <DeleteOutline />
            </IconButton>
          </span>
        </Tooltip>
      </div>
    </div>
  );
}
