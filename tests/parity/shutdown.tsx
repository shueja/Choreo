import { useEffect, useState, useSyncExternalStore } from "react";
import { createRoot } from "react-dom/client";
import { ServerSessionStore } from "../../src/document/ServerSessionStore";

const session = new ServerSessionStore();

function Fixture() {
  const [result, setResult] = useState("");
  const state = useSyncExternalStore(session.subscribe, session.getSnapshot);
  useEffect(() => {
    session.start();
    return () => session.stop();
  }, []);

  return (
    <>
      <button
        disabled={!state.connected}
        onClick={() => {
          setResult("waiting");
          void session.shutdown().then(
            () => setResult("closed"),
            (error: Error) => setResult(error.message)
          );
        }}
      >
        Close
      </button>
      <button
        onClick={() => {
          setResult("waiting");
          void session
            .shutdown(false, async () => "/projects/selected.chor")
            .then(
              () => setResult("closed"),
              (error: Error) => setResult(error.message)
            );
        }}
      >
        Close with save path
      </button>
      <button
        onClick={() => {
          setResult("waiting");
          void session
            .shutdown(false, async () => null)
            .then(
              () => setResult("closed"),
              (error: Error) => setResult(error.message)
            );
        }}
      >
        Cancel save path
      </button>
      <button
        onClick={() => {
          setResult("waiting");
          void session
            .shutdown(
              false,
              async () => "/projects/selected.chor",
              async (directory, snapshot) => {
                document.body.dataset.finalSnapshot = JSON.stringify({
                  directory,
                  snapshot
                });
              }
            )
            .then(
              () => setResult("closed"),
              (error: Error) => setResult(error.message)
            );
        }}
      >
        Close with final generation
      </button>
      <button
        onClick={() => {
          setResult("waiting");
          void session
            .shutdown(
              false,
              async () => "/projects/selected.chor",
              async () => {
                throw new Error("Java write failed");
              }
            )
            .then(
              () => setResult("closed"),
              (error: Error) => setResult(error.message)
            );
        }}
      >
        Close with failed generation
      </button>
      <button onClick={() => session.stop()}>Disconnect</button>
      <output>{result}</output>
      <span data-testid="session-revision">
        {state.snapshot?.revision ?? "none"}
      </span>
      <span data-testid="session-event">{state.lastEvent?.type ?? "none"}</span>
    </>
  );
}

createRoot(document.getElementById("root")!).render(<Fixture />);
