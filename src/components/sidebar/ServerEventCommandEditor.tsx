import { Add, Delete, DragHandle } from "@mui/icons-material";
import { IconButton, MenuItem, Select, TextField } from "@mui/material";
import {
  DragDropContext,
  Draggable,
  Droppable,
  type DraggableProvidedDragHandleProps,
  type DropResult
} from "@hello-pangea/dnd";
import type { PplibCommand } from "@choreo/document";
import ServerExpressionInput from "../input/ServerExpressionInput";

type CommandType = PplibCommand["type"] | "none";
type GroupCommand = Extract<
  PplibCommand,
  { type: "sequential" | "parallel" | "deadline" | "race" }
>;

const commandTypes: { value: CommandType; label: string }[] = [
  { value: "none", label: "None" },
  { value: "sequential", label: "Sequence" },
  { value: "parallel", label: "Parallel" },
  { value: "deadline", label: "Deadline" },
  { value: "race", label: "Race" },
  { value: "wait", label: "Wait" },
  { value: "named", label: "Named" }
];

function isGroup(command: PplibCommand): command is GroupCommand {
  return (
    command.type === "sequential" ||
    command.type === "parallel" ||
    command.type === "deadline" ||
    command.type === "race"
  );
}

function newCommand(type: CommandType): PplibCommand | null {
  switch (type) {
    case "none":
      return null;
    case "named":
      return { type, data: { name: "" } };
    case "wait":
      return { type, data: { waitTime: { exp: "0 s", val: 0 } } };
    default:
      return { type, data: { commands: [] } };
  }
}

function reorderGroup(
  command: PplibCommand,
  path: number[],
  source: number,
  destination: number
): PplibCommand {
  if (!isGroup(command)) {
    throw new Error("Cannot reorder a non-group event command");
  }
  const commands = [...command.data.commands];
  if (path.length > 0) {
    const [index, ...remaining] = path;
    const child = commands[index];
    if (!child) {
      throw new Error("Event command group no longer exists");
    }
    commands[index] = reorderGroup(child, remaining, source, destination);
  } else {
    const [moved] = commands.splice(source, 1);
    if (!moved) {
      throw new Error("Event command no longer exists");
    }
    commands.splice(destination, 0, moved);
  }
  return { ...command, data: { commands } };
}

interface NodeProps {
  command: PplibCommand | null;
  path: number[];
  disabled: boolean;
  onChange: (command: PplibCommand | null) => void | Promise<boolean>;
  onDelete?: () => void;
  dragHandleProps?: DraggableProvidedDragHandleProps | null;
}

function CommandNode({
  command,
  path,
  disabled,
  onChange,
  onDelete,
  dragHandleProps
}: NodeProps) {
  const groupId = ["root", ...path].join(".");
  return (
    <div
      style={{
        background: "var(--background-light-gray)",
        borderRadius: 8,
        padding: 8,
        display: "flex",
        flexDirection: "column",
        gap: 8
      }}
    >
      <div style={{ display: "flex", alignItems: "center", gap: 8 }}>
        {onDelete && (
          <span {...dragHandleProps} aria-label="Drag command">
            <DragHandle />
          </span>
        )}
        <Select
          SelectDisplayProps={{
            "aria-label":
              path.length === 0 ? "Command type" : `Command type ${groupId}`
          }}
          value={command?.type ?? "none"}
          variant="standard"
          size="small"
          disabled={disabled}
          onChange={(event) => {
            const type = commandTypes.find(
              (option) => option.value === event.target.value
            )?.value;
            if (type !== undefined) {
              const replacement = newCommand(type);
              if (
                command &&
                isGroup(command) &&
                replacement &&
                isGroup(replacement)
              ) {
                replacement.data.commands = command.data.commands;
              }
              onChange(replacement);
            }
          }}
        >
          {commandTypes
            .filter((option) => path.length === 0 || option.value !== "none")
            .map((option) => (
              <MenuItem key={option.value} value={option.value}>
                {option.label}
              </MenuItem>
            ))}
        </Select>
        {command?.type === "named" && (
          <TextField
            key={command.data.name ?? ""}
            slotProps={{ htmlInput: { "aria-label": "Command name" } }}
            defaultValue={command.data.name ?? ""}
            variant="standard"
            size="small"
            disabled={disabled}
            onBlur={(event) => {
              if (event.target.value !== (command.data.name ?? "")) {
                onChange({ ...command, data: { name: event.target.value } });
              }
            }}
            onKeyDown={(event) => {
              if (event.key === "Enter") {
                event.currentTarget.blur();
              }
            }}
          />
        )}
        {command?.type === "wait" && (
          <ServerExpressionInput
            title="Wait time"
            value={command.data.waitTime}
            enabled={!disabled}
            onCommit={(waitTime) =>
              onChange({ ...command, data: { waitTime } })
            }
          />
        )}
        {command && isGroup(command) && (
          <IconButton
            aria-label="Add subcommand"
            size="small"
            disabled={disabled}
            onClick={() =>
              onChange({
                ...command,
                data: {
                  commands: [
                    ...command.data.commands,
                    { type: "named", data: { name: "" } }
                  ]
                }
              })
            }
          >
            <Add fontSize="small" />
          </IconButton>
        )}
        {onDelete && (
          <IconButton
            aria-label="Delete subcommand"
            size="small"
            disabled={disabled}
            onClick={onDelete}
          >
            <Delete fontSize="small" />
          </IconButton>
        )}
      </div>
      {command && isGroup(command) && (
        <Droppable
          droppableId={groupId}
          type={groupId}
          isDropDisabled={disabled}
        >
          {(provided) => (
            <div
              ref={provided.innerRef}
              {...provided.droppableProps}
              style={{ display: "flex", flexDirection: "column", gap: 8 }}
            >
              {command.data.commands.map((child, index) => (
                <Draggable
                  key={`${groupId}.${index}`}
                  draggableId={`${groupId}.${index}`}
                  index={index}
                  isDragDisabled={disabled}
                >
                  {(provided) => (
                    <div ref={provided.innerRef} {...provided.draggableProps}>
                      <CommandNode
                        command={child}
                        path={[...path, index]}
                        disabled={disabled}
                        dragHandleProps={provided.dragHandleProps}
                        onChange={(replacement) => {
                          if (replacement === null) {
                            throw new Error("Subcommands cannot be empty");
                          }
                          return onChange({
                            ...command,
                            data: {
                              commands: command.data.commands.map(
                                (item, itemIndex) =>
                                  itemIndex === index ? replacement : item
                              )
                            }
                          });
                        }}
                        onDelete={() =>
                          onChange({
                            ...command,
                            data: {
                              commands: command.data.commands.filter(
                                (_item, itemIndex) => itemIndex !== index
                              )
                            }
                          })
                        }
                      />
                    </div>
                  )}
                </Draggable>
              ))}
              {provided.placeholder}
            </div>
          )}
        </Droppable>
      )}
    </div>
  );
}

interface Props {
  command: PplibCommand | null;
  disabled: boolean;
  onChange: (command: PplibCommand | null) => void | Promise<boolean>;
}

export default function ServerEventCommandEditor({
  command,
  disabled,
  onChange
}: Props) {
  function onDragEnd(result: DropResult) {
    if (
      !command ||
      !result.destination ||
      result.source.droppableId !== result.destination.droppableId ||
      result.source.index === result.destination.index
    ) {
      return;
    }
    const path = result.source.droppableId.split(".").slice(1).map(Number);
    onChange(
      reorderGroup(command, path, result.source.index, result.destination.index)
    );
  }

  return (
    <DragDropContext onDragEnd={onDragEnd}>
      <CommandNode
        command={command}
        path={[]}
        disabled={disabled}
        onChange={onChange}
      />
    </DragDropContext>
  );
}
