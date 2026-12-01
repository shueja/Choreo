import { Tooltip } from "@mui/material";
import { useEffect, useRef, useState } from "react";
import styles from "./InputList.module.css";

export interface ServerExpression<Value = unknown> {
  exp: string;
  val: Value;
}

interface Props<Value> {
  title: string;
  value: ServerExpression<Value>;
  enabled?: boolean;
  titleTooltip?: string;
  maxWidthCharacters?: number;
  hideTitle?: boolean;
  ariaLabel?: string;
  stretch?: boolean;
  onCommit: (expression: ServerExpression<Value>) => void | Promise<boolean>;
}

export default function ServerExpressionInput<Value>({
  title,
  value,
  enabled = true,
  titleTooltip,
  maxWidthCharacters,
  hideTitle = false,
  ariaLabel,
  stretch = false,
  onCommit
}: Props<Value>) {
  const [text, setText] = useState(value.exp);
  const [isValid, setIsValid] = useState(true);
  const [commitError, setCommitError] = useState<string | null>(null);
  const inputRef = useRef<HTMLInputElement | null>(null);
  const cancelBlurRef = useRef(false);
  const editVersionRef = useRef(0);

  useEffect(() => {
    editVersionRef.current += 1;
    setText(value.exp);
    setIsValid(true);
    setCommitError(null);
  }, [value.exp]);

  function validate(source: string): boolean {
    return source.trim().length > 0;
  }

  async function commit() {
    const valid = validate(text);
    setIsValid(valid);
    if (valid && text.trim() !== value.exp) {
      const version = editVersionRef.current;
      try {
        const result = await onCommit({ ...value, exp: text.trim() });
        if (result === false && version === editVersionRef.current) {
          setIsValid(false);
        }
      } catch (error) {
        if (version === editVersionRef.current) {
          setIsValid(false);
          setCommitError(
            error instanceof Error ? error.message : String(error)
          );
        }
      }
    }
  }

  const width = Math.min(text.length + 3, maxWidthCharacters ?? 48);

  return (
    <>
      {!hideTitle && (
        <Tooltip disableInteractive title={titleTooltip ?? ""}>
          <span
            className={`${styles.Title} ${enabled ? "" : styles.Disabled} ${titleTooltip ? styles.Tooltip : ""}`}
          >
            {title}
          </span>
        </Tooltip>
      )}
      <input
        ref={inputRef}
        aria-label={ariaLabel ?? title}
        aria-invalid={!isValid}
        type="text"
        className={`${styles.Number} ${styles.ExpressionInput} ${styles.ShowWhenDisabled} ${isValid ? "" : styles.Invalid}`}
        style={
          stretch ? { width: "100%", minWidth: 0 } : { minWidth: `${width}ch` }
        }
        disabled={!enabled}
        value={text}
        autoComplete="off"
        autoCorrect="off"
        autoCapitalize="off"
        spellCheck={false}
        onChange={(event) => {
          const next = event.target.value;
          editVersionRef.current += 1;
          setText(next);
          setIsValid(validate(next));
          setCommitError(null);
        }}
        onBlur={() => {
          if (cancelBlurRef.current) {
            cancelBlurRef.current = false;
          } else {
            void commit();
          }
        }}
        onKeyDown={(event) => {
          if (event.key === "Enter") {
            inputRef.current?.blur();
          }
          if (event.key === "Escape") {
            event.preventDefault();
            event.stopPropagation();
            editVersionRef.current += 1;
            cancelBlurRef.current = true;
            setText(value.exp);
            setIsValid(true);
            setCommitError(null);
            inputRef.current?.blur();
          }
        }}
        onClick={(event) => event.stopPropagation()}
      />
      {commitError && <span role="alert">{commitError}</span>}
    </>
  );
}
