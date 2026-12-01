import { useState } from "react";
import { createRoot } from "react-dom/client";
import ServerExpressionInput from "../../src/components/input/ServerExpressionInput";

function Fixture() {
  const [value, setValue] = useState({ exp: "2 m", val: 2 });
  const [commits, setCommits] = useState(0);

  return (
    <>
      <ServerExpressionInput
        title="Length"
        value={value}
        onCommit={async (next) => {
          if (next.exp === "invalid") {
            return false;
          }
          setValue(next);
          setCommits((count) => count + 1);
          return true;
        }}
      />
      <output aria-label="Commit count">{commits}</output>
    </>
  );
}

const root = document.getElementById("root");
if (!root) {
  throw new Error("Missing test root");
}
createRoot(root).render(<Fixture />);
