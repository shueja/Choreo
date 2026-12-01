import ReactDOM from "react-dom/client";
import App from "./App";
import "./styles.css";
import { ToastContainer } from "react-toastify";
import { invoke, isTauri } from "@tauri-apps/api/core";
import { getCurrentWindow } from "@tauri-apps/api/window";
import { confirm, message, save } from "@tauri-apps/plugin-dialog";
import { DesktopCloseController } from "./document/DesktopCloseController";
import { javaCodegen } from "./document/JavaCodegen";
import {
  configureDesktopApiOrigin,
  serverSession
} from "./document/ServerSessionStore";

const root = ReactDOM.createRoot(
  document.getElementById("root") as HTMLElement
);

async function start(): Promise<void> {
  if (isTauri()) {
    configureDesktopApiOrigin(await invoke<string>("server_url"));
    const window = getCurrentWindow();
    const controller = new DesktopCloseController({
      shutdown: async (discard) => {
        await serverSession.shutdown(
          discard,
          discard
            ? undefined
            : () =>
                save({
                  title: "Save project",
                  filters: [{ name: "Choreo project", extensions: ["chor"] }]
                }),
          discard
            ? undefined
            : (projectDirectory, snapshot) =>
                javaCodegen.generateFinal(projectDirectory, snapshot)
        );
      },
      confirmDiscard: (error) =>
        confirm(
          `Could not finish saving or generating Java files: ${error}\n\nExit without saving remaining changes?`,
          {
            title: "Unable to save",
            kind: "warning"
          }
        ),
      confirmForce: (error) =>
        confirm(
          `Could not finish shutting down: ${error}\n\nForce exit without waiting for cleanup?`,
          { title: "Unable to close", kind: "warning" }
        ),
      close: () => window.destroy()
    });
    await window.onCloseRequested((event) => {
      event.preventDefault();
      void controller.requestClose().catch((error: unknown) =>
        message(error instanceof Error ? error.message : String(error), {
          title: "Unable to close",
          kind: "error"
        })
      );
    });
  }

  root.render(
    <>
      <App />
      <ToastContainer
        position="top-right"
        autoClose={5000}
        hideProgressBar={false}
        newestOnTop={false}
        closeOnClick
        rtl={false}
        pauseOnFocusLoss
        draggable
        pauseOnHover
        theme="dark"
      />
    </>
  );
}

void start().catch((error: unknown) => {
  root.render(
    <div role="alert">
      Failed to start Choreo:{" "}
      {error instanceof Error ? error.message : String(error)}
    </div>
  );
});
