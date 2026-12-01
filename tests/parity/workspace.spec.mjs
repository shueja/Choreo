import { expect, test } from "@playwright/test";

test.beforeEach(async ({ page }) => {
  await page.goto("/tests/parity/workspace.html");
});

test("Escape clears the selected waypoint", async ({ page }) => {
  await page.getByText("Full Waypoint", { exact: true }).click();
  await expect(page.getByText("Waypoint 1", { exact: true })).toBeVisible();
  await page.keyboard.press("Escape");
  await expect(page.getByText("Waypoint 1", { exact: true })).toBeHidden();
});

test("waypoint navigation reopens the editor after selection is cleared", async ({
  page
}) => {
  await page.keyboard.press("Escape");
  await page.keyboard.press("ArrowRight");
  await expect(page.getByText("Waypoint 1", { exact: true })).toBeVisible();
});

test("new trajectories use unique Java-compatible default names", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?name-collisions");
  await page
    .getByRole("complementary")
    .getByRole("button", { name: "Add trajectory" })
    .click();
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const trajectory = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  expect(trajectory.name).toBe("NewPath_copy1");
});

test("duplicating a trajectory chooses an unused copy name", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?name-collisions");
  await page.getByRole("button", { name: "Duplicate trajectory" }).click();
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const trajectory = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  expect(trajectory.name).toBe("Test path_copy2");
});

test("renaming a trajectory rejects invalid identifiers", async ({ page }) => {
  await page.getByRole("tab", { name: "Test path" }).dblclick();
  const input = page.getByRole("textbox", { name: "Rename Test path" });
  await input.fill("not a name");
  await input.press("Enter");
  await expect(page.getByText(/Invalid trajectory name:/)).toBeVisible();
  await expect(page.locator("body")).not.toHaveAttribute("data-mutated");
});

test("renaming a trajectory rejects reserved language keywords", async ({
  page
}) => {
  await page.getByRole("tab", { name: "Test path" }).dblclick();
  const input = page.getByRole("textbox", { name: "Rename Test path" });
  await input.fill("class");
  await input.press("Enter");
  await expect(page.getByText(/Invalid trajectory name:/)).toBeVisible();
  await expect(page.locator("body")).not.toHaveAttribute("data-mutated");
});

test("renaming a trajectory rejects an existing name", async ({ page }) => {
  await page.goto("/tests/parity/workspace.html?name-collisions");
  await page.getByRole("tab", { name: "Test path", exact: true }).dblclick();
  const input = page.getByRole("textbox", { name: "Rename Test path" });
  await input.fill("NewPath");
  await input.press("Enter");
  await expect(
    page.getByText("A trajectory with that name already exists.")
  ).toBeVisible();
  await expect(page.locator("body")).not.toHaveAttribute("data-mutated");
});

test("renaming a trajectory accepts a unique identifier", async ({ page }) => {
  await page.getByRole("tab", { name: "Test path" }).dblclick();
  const input = page.getByRole("textbox", { name: "Rename Test path" });
  await input.fill("PickupPath");
  await input.press("Enter");
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const patch = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  expect(patch.name).toBe("PickupPath");
});

test("X and Z navigate waypoints without wrapping at the ends", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated=1");
  await page.getByText("Full Waypoint", { exact: true }).first().click();
  await page.keyboard.press("x");
  await expect(page.getByText("Waypoint 2", { exact: true })).toBeVisible();
  await page.keyboard.press("x");
  await expect(page.getByText("Waypoint 2", { exact: true })).toBeVisible();
  await page.keyboard.press("z");
  await expect(page.getByText("Waypoint 1", { exact: true })).toBeVisible();
  await page.keyboard.press("z");
  await expect(page.getByText("Waypoint 1", { exact: true })).toBeVisible();
});

test("F adds a full waypoint at the selected evaluated pose", async ({
  page
}) => {
  await page.getByText("Full Waypoint", { exact: true }).click();
  await page.keyboard.press("f");
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const waypoint = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  expect(waypoint.pose.exp).toBe("Pose2d(1 m, 1 m, 0 rad)");
  expect(waypoint.fixTranslation).toBe(true);
  expect(waypoint.fixHeading).toBe(true);
});

test("F adds a waypoint at the default pose when none is selected", async ({
  page
}) => {
  await page.keyboard.press("Escape");
  await page.keyboard.press("f");
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const waypoint = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  expect(waypoint.pose.exp).toBe("Pose2d(5 m, 5 m, 0 rad)");
});

test("F does not add a waypoint while the trajectory is generating", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated=1&running=1");
  await page.keyboard.press("f");
  await expect(page.locator("body")).not.toHaveAttribute("data-mutated");
});

test("waypoints can be reordered using the keyboard with the rendered revision", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated=1");
  await page.getByLabel("Reorder waypoint 1").focus();
  await page.keyboard.press("Space");
  await page.keyboard.press("ArrowDown");
  await page.keyboard.press("Space");
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const body = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  expect(body.params.waypoints.map((waypoint) => waypoint.uuid)).toEqual([
    "waypoint-2",
    "waypoint"
  ]);
  await expect(page.locator("body")).toHaveAttribute(
    "data-expected-revision",
    "1"
  );
});

test("waypoints cannot be reordered while generating", async ({ page }) => {
  await page.goto("/tests/parity/workspace.html?generated=1&running=1");
  await expect(page.getByLabel("Reorder waypoint 1")).not.toHaveAttribute(
    "data-rfd-drag-handle-draggable-id"
  );
});

test("copying and pasting a waypoint preserves its expression and inserts it after selection", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated=1");
  await page.getByText("Full Waypoint", { exact: true }).first().click();
  const copied = await page.evaluate(() => {
    const clipboard = new DataTransfer();
    window.dispatchEvent(
      new ClipboardEvent("copy", { clipboardData: clipboard, cancelable: true })
    );
    const text = clipboard.getData("text/plain");
    window.dispatchEvent(
      new ClipboardEvent("paste", {
        clipboardData: clipboard,
        cancelable: true
      })
    );
    return JSON.parse(text);
  });
  expect(copied.dataType).toBe("choreo/waypoint");
  expect(copied.pose.exp).toBe("Pose2d(1 m, 1 m, 0 rad)");
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const body = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  expect(body.params.waypoints.map((waypoint) => waypoint.pose.exp)).toEqual([
    copied.pose.exp,
    copied.pose.exp,
    "Pose2d(8 m, 1 m, 0 rad)"
  ]);
  expect(body.params.waypoints[1].uuid).not.toBe(body.params.waypoints[0].uuid);
  await expect(page.locator("body")).toHaveAttribute(
    "data-expected-revision",
    "1"
  );
});

test("pasting a reference waypoint preserves its component expressions", async ({
  page
}) => {
  await page.getByText("Full Waypoint", { exact: true }).click();
  await page.evaluate(() => {
    const clipboard = new DataTransfer();
    clipboard.setData(
      "text/plain",
      JSON.stringify({
        dataType: "choreo/waypoint",
        x: { exp: "1 m + 2 m", val: 3 },
        y: { exp: "2 m", val: 2 },
        heading: { exp: "90 deg", val: Math.PI / 2 },
        intervals: 15,
        split: true,
        fixTranslation: true,
        fixHeading: false,
        overrideIntervals: true
      })
    );
    window.dispatchEvent(
      new ClipboardEvent("paste", {
        clipboardData: clipboard,
        cancelable: true
      })
    );
  });
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const mutation = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  const waypoint = mutation.params.waypoints[1];
  expect(waypoint.pose.exp).toBe("Pose2d((1 m + 2 m), (2 m), (90 deg))");
  expect(waypoint.pose.val.translation).toEqual({ x: 3, y: 2 });
  expect(waypoint).toMatchObject({
    intervals: 15,
    split: true,
    fixTranslation: true,
    fixHeading: false,
    overrideIntervals: true
  });
});

test("reference clipboard waypoints with invalid component values are rejected", async ({
  page
}) => {
  await page.evaluate(() => {
    const clipboard = new DataTransfer();
    clipboard.setData(
      "text/plain",
      JSON.stringify({
        dataType: "choreo/waypoint",
        x: { exp: "1 m", val: null },
        y: { exp: "2 m", val: 2 },
        heading: { exp: "0 rad", val: 0 }
      })
    );
    window.dispatchEvent(
      new ClipboardEvent("paste", {
        clipboardData: clipboard,
        cancelable: true
      })
    );
  });
  await expect(page.getByText("Clipboard waypoint is invalid.")).toBeVisible();
  await expect(page.locator("body")).not.toHaveAttribute("data-mutated");
});

test("invalid clipboard waypoints report an error without changing the trajectory", async ({
  page
}) => {
  await page.evaluate(() => {
    const clipboard = new DataTransfer();
    clipboard.setData(
      "text/plain",
      JSON.stringify({ dataType: "choreo/waypoint" })
    );
    window.dispatchEvent(
      new ClipboardEvent("paste", {
        clipboardData: clipboard,
        cancelable: true
      })
    );
  });
  await expect(page.getByText("Clipboard waypoint is invalid.")).toBeVisible();
  await expect(page.locator("body")).not.toHaveAttribute("data-mutated");
});

test("pasting without a selected waypoint appends to the trajectory", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated=1");
  await page.getByText("Full Waypoint", { exact: true }).first().click();
  await page.evaluate(() => {
    const clipboard = new DataTransfer();
    window.dispatchEvent(
      new ClipboardEvent("copy", { clipboardData: clipboard, cancelable: true })
    );
    window.sessionStorage.setItem(
      "waypointClipboard",
      clipboard.getData("text/plain")
    );
  });
  await page.keyboard.press("Escape");
  await page.evaluate(() => {
    const clipboard = new DataTransfer();
    clipboard.setData(
      "text/plain",
      window.sessionStorage.getItem("waypointClipboard")
    );
    window.dispatchEvent(
      new ClipboardEvent("paste", {
        clipboardData: clipboard,
        cancelable: true
      })
    );
  });
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const body = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  expect(body.params.waypoints.map((waypoint) => waypoint.pose.exp)).toEqual([
    "Pose2d(1 m, 1 m, 0 rad)",
    "Pose2d(8 m, 1 m, 0 rad)",
    "Pose2d(1 m, 1 m, 0 rad)"
  ]);
});

test("copying selected text is not replaced by a waypoint", async ({
  page
}) => {
  await page.getByText("Full Waypoint", { exact: true }).click();
  const prevented = await page.evaluate(() => {
    const element = document.createElement("span");
    element.textContent = "Selected text";
    element.style.userSelect = "text";
    document.body.appendChild(element);
    const range = document.createRange();
    range.selectNodeContents(element);
    const selection = window.getSelection();
    selection.removeAllRanges();
    selection.addRange(range);
    const clipboard = new DataTransfer();
    const event = new ClipboardEvent("copy", {
      clipboardData: clipboard,
      cancelable: true
    });
    const prevented = !window.dispatchEvent(event);
    element.remove();
    return prevented;
  });
  expect(prevented).toBe(false);
});

test("pasting a waypoint while generating reports the edit lock", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated=1&running=1");
  await page.getByText("Full Waypoint", { exact: true }).first().click();
  await page.evaluate(() => {
    const clipboard = new DataTransfer();
    window.dispatchEvent(
      new ClipboardEvent("copy", { clipboardData: clipboard, cancelable: true })
    );
    window.dispatchEvent(
      new ClipboardEvent("paste", {
        clipboardData: clipboard,
        cancelable: true
      })
    );
  });
  await expect(
    page.getByText("The trajectory cannot be edited right now.")
  ).toBeVisible();
  await expect(page.locator("body")).not.toHaveAttribute("data-mutated");
});

test("waypoint clipboard handling does not intercept text input paste", async ({
  page
}) => {
  await page.getByRole("button", { name: "Main Menu" }).click();
  await page.getByText("Document Settings", { exact: true }).click();
  const prevented = await page
    .getByRole("textbox", { name: "Project name" })
    .evaluate((input) => {
      const clipboard = new DataTransfer();
      clipboard.setData(
        "text/plain",
        JSON.stringify({ dataType: "choreo/waypoint" })
      );
      return !input.dispatchEvent(
        new ClipboardEvent("paste", {
          clipboardData: clipboard,
          bubbles: true,
          cancelable: true
        })
      );
    });
  expect(prevented).toBe(false);
  await expect(page.locator("body")).not.toHaveAttribute("data-mutated");
});

test("undo shortcut displays a server failure", async ({ page }) => {
  await page.keyboard.press("Control+z");
  await expect(page.getByText("Unable to undo", { exact: true })).toBeVisible();
});

test("diagnostic export sends the current server snapshot to the desktop host", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?commands");
  await page.evaluate(() => {
    window.isTauri = true;
    window.__TAURI_INTERNALS__ = {
      invoke: async (command, args) => {
        document.body.dataset.diagnosticCommand = command;
        document.body.dataset.diagnosticArgs = JSON.stringify(args);
      }
    };
  });
  await page.getByRole("button", { name: "Main Menu" }).click();
  await page.getByText("Export Diagnostic Report", { exact: true }).click();
  await expect(page.locator("body")).toHaveAttribute(
    "data-diagnostic-command",
    "open_snapshot_diagnostic_file"
  );
  const args = JSON.parse(
    await page.locator("body").getAttribute("data-diagnostic-args")
  );
  expect(args.project.name).toBe("Test project");
  expect(args.trajectories[0].events[0].event.type).toBe("sequential");
});

test("diagnostic export reports desktop host errors", async ({ page }) => {
  await page.evaluate(() => {
    window.isTauri = true;
    window.__TAURI_INTERNALS__ = {
      invoke: async () => {
        throw new Error("Cannot write diagnostic report");
      }
    };
  });
  await page.getByRole("button", { name: "Main Menu" }).click();
  await page.getByText("Export Diagnostic Report", { exact: true }).click();
  await expect(page.getByText("Cannot write diagnostic report")).toBeVisible();
});

test("diagnostic export reports that it requires the desktop app in a browser", async ({
  page
}) => {
  await page.getByRole("button", { name: "Main Menu" }).click();
  await page.getByText("Export Diagnostic Report", { exact: true }).click();
  await expect(
    page.getByText("Diagnostic reports are available in the desktop app.")
  ).toBeVisible();
});

test("the project directory can be copied from the main menu", async ({
  page
}) => {
  await page.evaluate(() => {
    Object.defineProperty(navigator, "clipboard", {
      value: {
        writeText: async (text) => {
          document.body.dataset.copiedDirectory = text;
        }
      },
      configurable: true
    });
  });
  await page.getByRole("button", { name: "Main Menu" }).click();
  await expect(page.getByText("C:\\Projects\\Example")).toBeVisible();
  await page.getByRole("button", { name: "Copy project directory" }).click();
  await expect(page.locator("body")).toHaveAttribute(
    "data-copied-directory",
    "C:\\Projects\\Example"
  );
});

test("the project directory opens in the desktop file manager", async ({
  page
}) => {
  await page.evaluate(() => {
    window.isTauri = true;
    window.__TAURI_INTERNALS__ = {
      invoke: async (command, args) => {
        document.body.dataset.openDirectoryCommand = command;
        document.body.dataset.openDirectoryPath = args.path;
      }
    };
  });
  await page.getByRole("button", { name: "Main Menu" }).click();
  await page.getByRole("button", { name: "Open project directory" }).click();
  await expect(page.locator("body")).toHaveAttribute(
    "data-open-directory-command",
    "open_in_explorer"
  );
  await expect(page.locator("body")).toHaveAttribute(
    "data-open-directory-path",
    "C:\\Projects\\Example"
  );
});

test("an unsaved project has no directory actions", async ({ page }) => {
  await page.goto("/tests/parity/workspace.html?unsaved");
  await page.getByRole("button", { name: "Main Menu" }).click();
  await expect(
    page.getByRole("button", { name: "Copy project directory" })
  ).toHaveCount(0);
});

test("save as sends the chosen destination to the server", async ({ page }) => {
  await page.evaluate(() => {
    window.isTauri = true;
    window.__TAURI_INTERNALS__ = {
      invoke: async (command) => {
        if (command !== "plugin:dialog|save") {
          throw new Error(`Unexpected command: ${command}`);
        }
        return "C:\\Projects\\Copy\\Example.chor";
      }
    };
  });
  await page.getByRole("button", { name: "Main Menu" }).click();
  await page.getByText("Save Project As", { exact: true }).click();
  await expect(page.locator("body")).toHaveAttribute(
    "data-saved-project-path",
    "C:\\Projects\\Copy\\Example.chor"
  );
});

test("drive type choices match the supported project schema", async ({
  page
}) => {
  await page.getByRole("button", { name: "Main Menu" }).click();
  await page.getByText("Document Settings", { exact: true }).click();
  await page.getByRole("combobox", { name: "Drive type" }).click();
  await expect(page.getByRole("option")).toHaveText(["Swerve", "Differential"]);
  await page.getByRole("option", { name: "Differential" }).click();
  await expect(page.getByRole("textbox", { name: "Trackwidth" })).toBeVisible();
});

test("robot metrics update from the edited expression through the server", async ({
  page
}) => {
  await page.getByRole("button", { name: "Main Menu" }).click();
  await page.getByText("Document Settings", { exact: true }).click();
  await expect(page.getByRole("textbox", { name: "Floor speed" })).toHaveValue(
    "1.000 m/s"
  );
  await page.getByRole("textbox", { name: "Mass", exact: true }).fill("2 kg");
  await expect(page.getByRole("textbox", { name: "Floor speed" })).toHaveValue(
    "2.000 m/s"
  );
  expect(
    JSON.parse(
      await page.locator("body").getAttribute("data-robot-metrics-request")
    )
  ).toEqual({ projectId: "project", driveType: "Differential", mass: "2 kg" });
});

test("invalid robot metric expressions are reported instead of showing stale values", async ({
  page
}) => {
  await page.getByRole("button", { name: "Main Menu" }).click();
  await page.getByText("Document Settings", { exact: true }).click();
  await page
    .getByRole("textbox", { name: "Mass", exact: true })
    .fill("invalid");
  await expect(
    page.getByText("Robot metrics unavailable: Invalid mass expression")
  ).toBeVisible();
  await expect(page.getByRole("textbox", { name: "Floor speed" })).toHaveCount(
    0
  );
});

test("the code generation folder picker stores a project-relative path", async ({
  page
}) => {
  await page.evaluate(() => {
    window.isTauri = true;
    window.__TAURI_INTERNALS__ = {
      invoke: async (command, args) => {
        if (command === "plugin:dialog|open") {
          return "C:\\Projects\\src\\main\\java";
        }
        if (command === "relative_codegen_folder") {
          document.body.dataset.codegenPaths = JSON.stringify(args);
          return "..\\src\\main\\java";
        }
        throw new Error(`Unexpected command: ${command}`);
      }
    };
  });
  await page.getByRole("button", { name: "Main Menu" }).click();
  await page.getByText("Document Settings", { exact: true }).click();
  await page
    .getByRole("button", { name: "Choose code generation folder" })
    .click();
  await expect(
    page.getByRole("textbox", { name: "Code generation root" })
  ).toHaveValue("..\\src\\main\\java");
  expect(
    JSON.parse(await page.locator("body").getAttribute("data-codegen-paths"))
  ).toEqual({
    projectDirectory: "C:\\Projects\\Example",
    folder: "C:\\Projects\\src\\main\\java"
  });
});

test("cancelling the code generation folder picker keeps the draft", async ({
  page
}) => {
  await page.evaluate(() => {
    window.isTauri = true;
    window.__TAURI_INTERNALS__ = {
      invoke: async (command) => {
        if (command === "plugin:dialog|open") {
          return null;
        }
        throw new Error(`Unexpected command: ${command}`);
      }
    };
  });
  await page.getByRole("button", { name: "Main Menu" }).click();
  await page.getByText("Document Settings", { exact: true }).click();
  const root = page.getByRole("textbox", { name: "Code generation root" });
  await root.fill("existing");
  await page
    .getByRole("button", { name: "Choose code generation folder" })
    .click();
  await expect(root).toHaveValue("existing");
});

test("the save indicator prompts for a project without a save location", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?unsaved");
  await page.getByRole("button", { name: "Save project", exact: true }).click();
  await expect(page.locator("body")).toHaveAttribute(
    "data-save-requested",
    "true"
  );
  await page.getByRole("button", { name: "Main Menu" }).click();
  await expect(
    page.getByText("Project not saved", { exact: true })
  ).toBeVisible();
});

test("the desktop save indicator saves to the chosen project path", async ({
  page
}) => {
  await page.addInitScript(() => {
    window.isTauri = true;
    window.__TAURI_INTERNALS__ = {
      invoke: async (command) => {
        if (command !== "plugin:dialog|save") {
          throw new Error(`Unexpected command: ${command}`);
        }
        return "C:\\Projects\\Example.chor";
      }
    };
  });
  await page.goto("/tests/parity/workspace.html?unsaved");
  await page.getByRole("button", { name: "Save project", exact: true }).click();
  await expect(page.locator("body")).toHaveAttribute(
    "data-saved-project-path",
    "C:\\Projects\\Example.chor"
  );
});

test("the save indicator retries a blocked save", async ({ page }) => {
  await page.goto("/tests/parity/workspace.html?save-blocked");
  await page.getByRole("button", { name: "Retry saving project" }).click();
  await expect(page.locator("body")).toHaveAttribute(
    "data-save-requested",
    "true"
  );
  await page.getByRole("button", { name: "Main Menu" }).click();
  await expect(page.getByText("Saving failed", { exact: true })).toBeVisible();
});

test("the code generation folder picker requires a saved project", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?unsaved");
  await page.evaluate(() => {
    window.isTauri = true;
  });
  await page.getByRole("button", { name: "Main Menu" }).click();
  await page.getByText("Document Settings", { exact: true }).click();
  await page
    .getByRole("button", { name: "Choose code generation folder" })
    .click();
  await expect(
    page
      .getByRole("dialog")
      .getByText("Save the project before choosing a code generation folder.")
  ).toBeVisible();
});

test("code generation requests the authoritative project revision", async ({
  page
}) => {
  const requests = [];
  await page.route("**/java-codegen", async (route) => {
    requests.push({
      body: route.request().postDataJSON(),
      revision: route.request().headers()["if-match"]
    });
    await route.fulfill({ json: { generated: true } });
  });
  await page.goto("/tests/parity/workspace.html?codegen&generated");
  await expect.poll(() => requests.length).toBeGreaterThan(0);
  expect(requests[0].body).toEqual({
    projectDirectory: "C:\\Projects\\Example",
    obsoleteRoots: []
  });
  expect(requests[0].revision).toMatch(/^"revision-\d+"$/);
});

test("path configuration edits the target interval expression", async ({
  page
}) => {
  await page.getByRole("button", { name: "Options for Test path" }).click();
  await page.getByRole("menuitem", { name: "Path Config" }).click();
  const interval = page.getByRole("textbox", { name: "Target interval" });
  await interval.fill("40 ms");
  await interval.press("Enter");
  await expect(page.locator("body")).toHaveAttribute(
    "data-mutation",
    /targetDt/
  );
  const mutation = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  expect(mutation).toEqual({ params: { targetDt: { exp: "40 ms" } } });
});

test("path configuration cannot edit the target interval during generation", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?running");
  await page.getByRole("button", { name: "Options for Test path" }).click();
  await page.getByRole("menuitem", { name: "Path Config" }).click();
  await expect(
    page.getByRole("textbox", { name: "Target interval" })
  ).toBeDisabled();
});

test("code generation reports a write failure", async ({ page }) => {
  await page.route("**/java-codegen", async (route) => {
    await route.fulfill({
      status: 422,
      json: { code: "CODEGEN_FAILED", message: "Cannot write Java files" }
    });
  });
  await page.goto("/tests/parity/workspace.html?codegen");
  await expect(
    page.getByText("Java code generation failed: Cannot write Java files")
  ).toBeVisible();
});

test("the code generation error can be retried", async ({ page }) => {
  let attempts = 0;
  await page.route("**/java-codegen", async (route) => {
    attempts++;
    await route.fulfill(
      attempts === 1
        ? {
            status: 422,
            json: { code: "CODEGEN_FAILED", message: "Cannot write Java files" }
          }
        : { json: { generated: true } }
    );
  });
  await page.goto("/tests/parity/workspace.html?codegen");
  await page.getByRole("button", { name: "Retry" }).click();
  await expect(
    page.getByText("Java code generation failed: Cannot write Java files")
  ).toHaveCount(0);
});

test("code generation serializes writes and skips superseded snapshots", async ({
  page
}) => {
  const calls = await page.evaluate(async () => {
    const { JavaCodegen } = await import("/src/document/JavaCodegen.ts");
    const { serverSession } =
      await import("/src/document/ServerSessionStore.ts");
    const manager = new JavaCodegen();
    const calls = [];
    let releaseFirst;
    let markStarted;
    const started = new Promise((resolve) => {
      markStarted = resolve;
    });
    const first = new Promise((resolve) => {
      releaseFirst = resolve;
    });
    serverSession.generateJava = async (_directory, snapshot) => {
      calls.push(snapshot.project.name);
      if (snapshot.project.name === "first") {
        markStarted();
        await first;
      }
    };
    const snapshot = (name) => ({
      project: { name, uuid: "project-id", codegen: { root: "root" } },
      trajectories: []
    });
    manager.schedule("project", snapshot("first"), () => {});
    await started;
    manager.schedule("project", snapshot("superseded"), () => {});
    manager.schedule("project", snapshot("latest"), () => {});
    releaseFirst();
    await manager.flush();
    return calls;
  });
  expect(calls).toEqual(["first", "latest"]);
});

test("code generation flush reports failed writes and recovers after retry", async ({
  page
}) => {
  const result = await page.evaluate(async () => {
    const { JavaCodegen } = await import("/src/document/JavaCodegen.ts");
    const { serverSession } =
      await import("/src/document/ServerSessionStore.ts");
    const manager = new JavaCodegen();
    let fail = true;
    serverSession.generateJava = async () => {
      if (fail) {
        throw new Error("Write failed");
      }
    };
    const snapshot = {
      project: { uuid: "project-id", codegen: { root: "root" } },
      trajectories: []
    };
    manager.schedule("project", snapshot, () => {});
    let message = "";
    try {
      await manager.flush();
    } catch (error) {
      message = error.message;
    }
    fail = false;
    manager.schedule("project", snapshot, () => {});
    await manager.flush();
    return message;
  });
  expect(result).toBe("Java code generation failed: Write failed");
});

test("final code generation completes even when the workspace clears its queue", async ({
  page
}) => {
  const calls = await page.evaluate(async () => {
    const { JavaCodegen } = await import("/src/document/JavaCodegen.ts");
    const { serverSession } =
      await import("/src/document/ServerSessionStore.ts");
    const manager = new JavaCodegen();
    const calls = [];
    serverSession.generateJava = async (_directory, snapshot) =>
      calls.push(snapshot.project.name);
    const snapshot = {
      project: { name: "saved", uuid: "project-id", codegen: { root: "root" } },
      trajectories: []
    };
    const final = manager.generateFinal("project", snapshot);
    manager.clear();
    await final;
    return calls;
  });
  expect(calls).toEqual(["saved"]);
});

test("final code generation reports a write failure after the workspace clears", async ({
  page
}) => {
  const message = await page.evaluate(async () => {
    const { JavaCodegen } = await import("/src/document/JavaCodegen.ts");
    const { serverSession } =
      await import("/src/document/ServerSessionStore.ts");
    const manager = new JavaCodegen();
    serverSession.generateJava = async () => {
      throw new Error("Write failed");
    };
    const snapshot = {
      project: { uuid: "project-id", codegen: { root: "root" } },
      trajectories: []
    };
    const final = manager.generateFinal("project", snapshot);
    manager.clear();
    try {
      await final;
      return "unexpected success";
    } catch (error) {
      return error.message;
    }
  });
  expect(message).toBe("Write failed");
});

test("final code generation cleans up a superseded output root", async ({
  page
}) => {
  const calls = await page.evaluate(async () => {
    const { JavaCodegen } = await import("/src/document/JavaCodegen.ts");
    const { serverSession } =
      await import("/src/document/ServerSessionStore.ts");
    const manager = new JavaCodegen();
    const calls = [];
    serverSession.generateJava = async (directory, snapshot, obsoleteRoots) =>
      calls.push({ directory, snapshot, obsoleteRoots });
    const snapshot = (root) => ({
      project: { uuid: "project-id", codegen: { root } },
      trajectories: []
    });
    manager.schedule("project", snapshot("old-root"), () => {});
    await manager.generateFinal("project", snapshot("new-root"));
    return calls;
  });
  expect(calls).toHaveLength(1);
  expect(calls[0].obsoleteRoots).toEqual(["old-root"]);
});

test("changing the code generation root cleans up the previous root", async ({
  page
}) => {
  const calls = await page.evaluate(async () => {
    const { JavaCodegen } = await import("/src/document/JavaCodegen.ts");
    const { serverSession } =
      await import("/src/document/ServerSessionStore.ts");
    const manager = new JavaCodegen();
    const calls = [];
    serverSession.generateJava = async (directory, snapshot, obsoleteRoots) =>
      calls.push({ directory, snapshot, obsoleteRoots });
    const snapshot = (root) => ({
      project: { uuid: "project-id", codegen: { root } },
      trajectories: []
    });
    manager.schedule("project", snapshot("old-root"), () => {});
    await manager.flush();
    manager.schedule("project", snapshot("new-root"), () => {});
    await manager.flush();
    return calls;
  });
  expect(calls[1].obsoleteRoots).toEqual(["old-root"]);
});

test("switching projects does not remove another project's generated files", async ({
  page
}) => {
  const calls = await page.evaluate(async () => {
    const { JavaCodegen } = await import("/src/document/JavaCodegen.ts");
    const { serverSession } =
      await import("/src/document/ServerSessionStore.ts");
    const manager = new JavaCodegen();
    const calls = [];
    serverSession.generateJava = async (directory, snapshot, obsoleteRoots) =>
      calls.push({ directory, snapshot, obsoleteRoots });
    const snapshot = (uuid, root) => ({
      project: { uuid, codegen: { root } },
      trajectories: []
    });
    manager.schedule("project", snapshot("first", "old-root"), () => {});
    await manager.flush();
    manager.schedule("project", snapshot("second", "new-root"), () => {});
    await manager.flush();
    return calls;
  });
  expect(calls[1].obsoleteRoots).toEqual([]);
});

test("a waypoint can reference an existing namespaced pose variable", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?poses");
  await page.getByText("Full Waypoint", { exact: true }).click();
  await page.getByRole("combobox", { name: "Pose variable" }).click();
  await page.getByRole("option", { name: "field.start" }).click();
  await expect
    .poll(async () => {
      const mutation = await page.locator("body").getAttribute("data-mutation");
      return mutation ? JSON.parse(mutation).pose?.exp : null;
    })
    .toBe("field.start");
});

test("creating a pose variable preserves the waypoint expression and assigns it", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?poses");
  await page.getByText("Full Waypoint", { exact: true }).click();
  await page.getByRole("combobox", { name: "Pose variable" }).fill("pickup");
  await page.getByRole("option", { name: 'Add this pose as "pickup"' }).click();
  await expect
    .poll(async () => {
      const mutations = await page
        .locator("body")
        .getAttribute("data-mutations");
      return mutations ? JSON.parse(mutations).length : 0;
    })
    .toBe(2);
  const mutations = JSON.parse(
    await page.locator("body").getAttribute("data-mutations")
  );
  const variable = Object.values(mutations[0].body.variables.variables)[0];
  expect(variable.expression).toBe("Pose2d(1 m, 1 m, 0 rad)");
  expect(variable.type).toBe("Pose2d");
  expect(mutations[1].body.pose.exp).toBe("pickup");
});

test("an invalid pose variable name is reported without a mutation", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?poses");
  await page.getByText("Full Waypoint", { exact: true }).click();
  await page.getByRole("combobox", { name: "Pose variable" }).fill("123");
  await page.getByRole("option", { name: 'Add this pose as "123"' }).click();
  await expect(page.getByText("Enter a valid variable name.")).toBeVisible();
  await expect(page.locator("body")).not.toHaveAttribute("data-mutations");
});

test("a failed pose assignment reports that the variable was created", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?poses&fail-pose-assignment");
  await page.getByText("Full Waypoint", { exact: true }).click();
  await page.getByRole("combobox", { name: "Pose variable" }).fill("pickup");
  await page.getByRole("option", { name: 'Add this pose as "pickup"' }).click();
  await expect(
    page.getByText(
      'Created pose variable "pickup", but could not assign it: Waypoint is locked'
    )
  ).toBeVisible();
});

test("generated markers use the interpolated offset position", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated=1");
  await expect(page.locator('[data-event-marker="marker"]')).toHaveAttribute(
    "transform",
    /^translate\(5 1\)/
  );
  await expect(page.locator('[data-event-marker="marker"]')).toHaveCount(1);
  const parentTransform = await page
    .locator('[data-event-marker="marker"]')
    .evaluate((element) => element.parentElement?.getAttribute("transform"));
  expect(parentTransform).toMatch(/^matrix\(/);
});

test("unresolved markers are not drawn on the field", async ({ page }) => {
  await page.goto("/tests/parity/workspace.html?generated=1");
  await expect(page.locator('[data-event-marker="unresolved"]')).toHaveCount(0);
});

test("marker offsets before the trajectory clamp to the first sample", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated=1&before=1");
  await expect(page.locator('[data-event-marker="marker"]')).toHaveAttribute(
    "transform",
    /^translate\(0 1\)/
  );
});

test("marker offsets after the trajectory clamp to the last sample", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated=1&after=1");
  await expect(page.locator('[data-event-marker="marker"]')).toHaveAttribute(
    "transform",
    /^translate\(10 1\)/
  );
});

test("scrubbing animates the robot between generated samples", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated=1");
  await page.getByRole("slider", { name: "Path animation time" }).fill("5");
  await expect(page.locator("[data-animated-robot]")).toHaveAttribute(
    "transform",
    "translate(5 1) rotate(0)"
  );
});

test("the playback timeline displays generated waypoint and event markers", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated=1");
  await expect(page.locator("[data-slider-waypoint]")).toHaveCount(2);
  await expect(page.locator('[data-slider-marker="marker"]')).toHaveCount(1);
  await expect(page.locator('[data-slider-marker="unresolved"]')).toHaveCount(
    0
  );
});

test("the playback timeline omits event markers outside the trajectory", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated=1&after=1");
  await expect(page.locator("[data-slider-marker]")).toHaveCount(0);
});

test("playback loops after reaching the end of a trajectory", async ({
  page
}) => {
  await page.clock.install();
  await page.goto("/tests/parity/workspace.html?generated=1");
  await page.getByRole("button", { name: "Play path animation" }).click();
  await page.clock.runFor(11000);
  await expect(
    page.getByRole("button", { name: "Pause path animation" })
  ).toBeVisible();
  const timestamp = Number(
    await page.getByRole("slider", { name: "Path animation time" }).inputValue()
  );
  expect(timestamp).toBeGreaterThan(0);
  expect(timestamp).toBeLessThan(2);
});

test("playback interpolates heading across the shortest rotation", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated=1&turn=1");
  await page.getByRole("slider", { name: "Path animation time" }).fill("5");
  const transform = await page
    .locator("[data-animated-robot]")
    .getAttribute("transform");
  const angle = Number(transform.match(/rotate\(([^)]+)\)/)?.[1]);
  expect(angle).toBeCloseTo(180, 5);
});

test("clicking a generated marker opens its editor", async ({ page }) => {
  await page.goto("/tests/parity/workspace.html?generated=1");
  await page.locator('[data-event-marker="marker"] path').click();
  await expect(
    page.getByText("Changes to waypoint target take effect after regeneration.")
  ).toBeVisible();
});

test("replacing a command sends the entire command without stale group data", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated=1&commands=1");
  await page.locator('[data-event-marker="marker"] path').click();
  await page
    .getByRole("combobox", { name: "Command type", exact: true })
    .click();
  await page.getByRole("option", { name: "Wait" }).click();
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const body = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  expect(body.events[0].event).toEqual({
    type: "wait",
    data: { waitTime: { exp: "0 s", val: 0 } }
  });
  expect(body.events[1].uuid).toBe("unresolved");
  await expect(page.locator("body")).toHaveAttribute(
    "data-expected-revision",
    "1"
  );
});

test("nested wait expressions are sent as expressions", async ({ page }) => {
  await page.goto("/tests/parity/workspace.html?generated=1&commands=1");
  await page.locator('[data-event-marker="marker"] path').click();
  await page.getByRole("textbox", { name: "Wait time" }).fill("2 s");
  await page.getByRole("textbox", { name: "Wait time" }).press("Enter");
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const body = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  expect(body.events[0].event.data.commands[1].data.waitTime.exp).toBe("2 s");
});

test("changing a group type preserves its subcommands", async ({ page }) => {
  await page.goto("/tests/parity/workspace.html?generated=1&commands=1");
  await page.locator('[data-event-marker="marker"] path').click();
  await page
    .getByRole("combobox", { name: "Command type", exact: true })
    .click();
  await page.getByRole("option", { name: "Parallel" }).click();
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const body = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  expect(body.events[0].event.type).toBe("parallel");
  expect(
    body.events[0].event.data.commands.map((command) => command.type)
  ).toEqual(["named", "wait"]);
});

test("selecting None clears the marker command", async ({ page }) => {
  await page.goto("/tests/parity/workspace.html?generated=1&commands=1");
  await page.locator('[data-event-marker="marker"] path').click();
  await page
    .getByRole("combobox", { name: "Command type", exact: true })
    .click();
  await page.getByRole("option", { name: "None" }).click();
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const body = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  expect(body.events[0].event).toBeNull();
});

test("running generation locks command editing", async ({ page }) => {
  await page.goto(
    "/tests/parity/workspace.html?generated=1&commands=1&running=1"
  );
  await page.locator('[data-event-marker="marker"] path').click();
  await expect(
    page.getByRole("combobox", { name: "Command type", exact: true })
  ).toHaveAttribute("aria-disabled", "true");
  await expect(
    page.getByRole("button", { name: "Add subcommand" })
  ).toBeDisabled();
  await expect(page.getByRole("textbox", { name: "Wait time" })).toBeDisabled();
});

test("subcommands can be reordered using the keyboard", async ({ page }) => {
  await page.goto("/tests/parity/workspace.html?generated=1&commands=1");
  await page.locator('[data-event-marker="marker"] path').click();
  const handle = page.getByLabel("Drag command").first();
  await handle.focus();
  await page.keyboard.press("Space");
  await page.keyboard.press("ArrowDown");
  await page.keyboard.press("Space");
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const body = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  expect(
    body.events[0].event.data.commands.map((command) => command.type)
  ).toEqual(["wait", "named"]);
});

test("generated markers remain visible when waypoints are hidden", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated=1");
  await page.getByRole("button", { name: "View layers" }).click();
  await page.getByRole("menuitem", { name: "Waypoints" }).click();
  await expect(page.locator('[data-event-marker="marker"]')).toBeVisible();
});

test("the flipped trajectory mirrors generated markers without duplicating waypoints", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated=1");
  await page.getByRole("button", { name: "View layers" }).click();
  await page.getByRole("menuitem", { name: "Flipped Trajectory" }).click();
  const flipped = page.locator("[data-flipped-trajectory]");
  await expect(flipped).toHaveAttribute(
    "transform",
    "translate(16.541 8.0692) rotate(180)"
  );
  await expect(flipped.locator('[data-event-marker="marker"]')).toHaveCount(1);
  await expect(
    page.locator('[data-waypoint-handle="translation"]')
  ).toHaveCount(2);
  await page.keyboard.press("Escape");
  await flipped.locator('[data-event-marker="marker"] path').click();
  await expect(
    page.getByText("Changes to waypoint target take effect after regeneration.")
  ).toBeVisible();
});

test("the linear velocity gradient uses the robot's maximum floor speed", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated&gradient");
  await expect(page.locator('[data-generated-segment="0"]')).toHaveAttribute(
    "stroke",
    "hsl(100, 100%, 50%)"
  );
});

test("a reconnected running generation displays its latest preview", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?running&generated&preview");
  await expect(page.locator('[data-generated-segment="0"]')).toHaveAttribute(
    "x1",
    "2"
  );
  await expect(page.locator('[data-generated-segment="0"]')).toHaveAttribute(
    "x2",
    "4"
  );
});

test("cancelling a preview restores the last successful trajectory", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?running&generated&preview");
  await expect(page.locator('[data-generated-segment="0"]')).toHaveAttribute(
    "x1",
    "2"
  );
  await page.getByRole("button", { name: "Cancel generation" }).click();
  await expect(page.locator('[data-generated-segment="0"]')).toHaveAttribute(
    "x1",
    "0"
  );
});

test("the split trajectory gradient colors segments on either side of a split", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated&gradient");
  await page.getByRole("button", { name: "Path gradients" }).click();
  await page.getByRole("menuitem", { name: "Split Trajectories" }).click();
  await expect(page.locator('[data-generated-segment="0"]')).toHaveAttribute(
    "stroke",
    "var(--select-yellow)"
  );
  await expect(page.locator('[data-generated-segment="1"]')).toHaveAttribute(
    "stroke",
    /^hsl\(/
  );
});

test("the flipped trajectory uses the selected path gradient", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated&gradient");
  await page.getByRole("button", { name: "View layers" }).click();
  await page.getByRole("menuitem", { name: "Flipped Trajectory" }).click();
  const flipped = page.locator("[data-flipped-trajectory]");
  await expect(flipped.locator('[data-generated-segment="0"]')).toHaveAttribute(
    "stroke",
    "hsl(100, 100%, 50%)"
  );
});

test("an invalid maximum speed reports why the velocity gradient is unavailable", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated&zero-speed");
  await expect(
    page.getByText(
      "The linear velocity gradient requires positive motor free speed, gearing, and wheel radius."
    )
  ).toBeVisible();
  await expect(page.locator("[data-generated-segment]")).toHaveCount(0);
});

test("the selected gradient persists after reloading the workspace", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated&gradient");
  await page.getByRole("button", { name: "Path gradients" }).click();
  await page.getByRole("menuitem", { name: "Linear Acceleration" }).click();
  await page.reload();
  await expect(page.locator('[data-generated-segment="0"]')).toHaveAttribute(
    "stroke",
    "hsl(0, 100%, 50%)"
  );
});

test("the focus range hides waypoints outside the selected range", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated");
  await page.getByRole("button", { name: "View layers" }).click();
  await page.getByRole("menuitem", { name: "Focus" }).click();
  await page.keyboard.press("Escape");
  const handles = page.locator('[data-waypoint-handle="translation"]');
  await expect(handles).toHaveCount(2);
  const end = page.getByRole("slider", { name: "Last visible waypoint" });
  await end.focus();
  await page.keyboard.press("Home");
  await expect(handles).toHaveCount(1);
});

test("turning focus off restores waypoints outside the selected range", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated");
  await page.getByRole("button", { name: "View layers" }).click();
  await page.getByRole("menuitem", { name: "Focus" }).click();
  await page.keyboard.press("Escape");
  await page.getByRole("slider", { name: "Last visible waypoint" }).focus();
  await page.keyboard.press("Home");
  await page.getByRole("button", { name: "View layers" }).click();
  await page.getByRole("menuitem", { name: "Focus" }).click();
  await expect(
    page.locator('[data-waypoint-handle="translation"]')
  ).toHaveCount(2);
});

test("zoom to fit centers the selected trajectory's waypoints", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated=1");
  await page.getByRole("button", { name: "Zoom to fit trajectory" }).click();
  const field = page.getByLabel("Trajectory field. Click to add a waypoint.");
  const handles = field.locator('[data-waypoint-handle="translation"]');
  await expect
    .poll(async () => {
      const bounds = await field.locator("svg").boundingBox();
      const first = await handles.nth(0).boundingBox();
      const last = await handles.nth(1).boundingBox();
      const midpoint =
        (first.x + first.width / 2 + last.x + last.width / 2) / 2;
      return Math.abs(midpoint - (bounds.x + bounds.width / 2));
    })
    .toBeLessThan(2);
});

test("zoom to fit is disabled without waypoints", async ({ page }) => {
  await page.goto("/tests/parity/workspace.html?empty=1");
  await expect(
    page.getByRole("button", { name: "Zoom to fit trajectory" })
  ).toBeDisabled();
});

test("field zoom shortcuts dispatch zoom and fit actions", async ({ page }) => {
  await page.evaluate(() => {
    window.zoomActions = [];
    for (const name of ["zoomIn", "zoomOut", "center"]) {
      window.addEventListener(name, () => window.zoomActions.push(name));
    }
  });
  await page.keyboard.press("Control+=");
  await page.keyboard.press("Control+-");
  await page.keyboard.press("Control+0");
  await expect
    .poll(() => page.evaluate(() => window.zoomActions))
    .toEqual(["zoomIn", "zoomOut", "center"]);
});

test("shifted zoom shortcuts remain available", async ({ page }) => {
  await page.evaluate(() => {
    window.zoomActions = [];
    for (const name of ["zoomIn", "zoomOut"]) {
      window.addEventListener(name, () => window.zoomActions.push(name));
    }
  });
  await page.keyboard.press("Control+Shift+=");
  await page.keyboard.press("Control+Shift+-");
  await expect
    .poll(() => page.evaluate(() => window.zoomActions))
    .toEqual(["zoomIn", "zoomOut"]);
});

test("workspace shortcut updates preserve playback and zoom hotkeys", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated=1");
  await page.evaluate(() => {
    window.zoomActions = [];
    window.addEventListener("center", () => window.zoomActions.push("center"));
  });
  await page.keyboard.press("Escape");
  await page.keyboard.press("Control+0");
  await expect
    .poll(() => page.evaluate(() => window.zoomActions))
    .toEqual(["center"]);
  await page.keyboard.press("Space");
  await expect(
    page.getByRole("button", { name: "Pause path animation" })
  ).toBeVisible();
  await page.keyboard.press("Escape");
  await page.keyboard.press("Space");
  await expect(
    page.getByRole("button", { name: "Play path animation" })
  ).toBeVisible();
});

test("field zoom shortcuts do not intercept expression editing", async ({
  page
}) => {
  await page.getByText("Full Waypoint", { exact: true }).click();
  await page.evaluate(() => {
    window.zoomActions = [];
    window.addEventListener("center", () => window.zoomActions.push("center"));
  });
  await page.getByRole("textbox", { name: "X (m)" }).focus();
  await page.keyboard.press("Control+0");
  expect(await page.evaluate(() => window.zoomActions)).toEqual([]);
});

test("the event marker field tool targets the clicked waypoint", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?generated=1");
  await page.getByRole("button", { name: "Event Marker", exact: true }).click();
  await page.locator('[data-event-target="waypoint-2"]').click();
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const body = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  expect(body.from.target).toEqual({ uuid: "waypoint-2" });
  expect(body.from.targetTime).toBe(10);
});

test("selecting a waypoint tool exits marker placement", async ({ page }) => {
  await page.getByRole("button", { name: "Event Marker", exact: true }).click();
  await expect(page.locator("[data-event-target]")).toHaveCount(1);
  await page.getByRole("button", { name: "Full Waypoint" }).click();
  await expect(page.locator("[data-event-target]")).toHaveCount(0);
});

test("waypoint keyboard shortcuts exit marker placement", async ({ page }) => {
  await page.getByRole("button", { name: "Event Marker", exact: true }).click();
  await expect(page.locator("[data-event-target]")).toHaveCount(1);
  await page.keyboard.press("2");
  await expect(page.locator("[data-event-target]")).toHaveCount(0);
  await expect(
    page.getByRole("button", { name: "Translation Waypoint" })
  ).toHaveAttribute("aria-pressed", "true");
});

test("shifted translation shortcuts move a waypoint by the larger step", async ({
  page
}) => {
  await page.getByText("Full Waypoint", { exact: true }).click();
  await page.keyboard.press("Shift+d");
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const patch = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  expect(patch.pose.exp).toContain("1.5 m");
});

test("shifted rotation shortcuts rotate by an eighth turn", async ({
  page
}) => {
  await page.getByText("Full Waypoint", { exact: true }).click();
  await page.keyboard.press("Shift+q");
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const patch = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  const heading = Number(patch.pose.exp.match(/,\s*([^ ]+)\s+rad\)$/)?.[1]);
  expect(heading).toBeCloseTo(Math.PI / 4);
});

test("document settings expose the keyboard shortcut reference", async ({
  page
}) => {
  await page.getByRole("button", { name: "Main Menu" }).click();
  await page.getByText("Document Settings", { exact: true }).click();
  await page.getByText("Keyboard shortcuts", { exact: true }).click();
  await page.getByRole("button", { name: "WAYPOINTS" }).click();
  await expect(
    page.getByText("Add waypoint type selected in navbar at click position")
  ).toBeVisible();
});

test("a single field click adds a waypoint with the selected tool", async ({
  page
}) => {
  const field = page.getByLabel("Trajectory field. Click to add a waypoint.");
  await field.click({ position: { x: 80, y: 80 } });
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const waypoint = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  expect(waypoint.fixTranslation).toBe(true);
  expect(waypoint.fixHeading).toBe(true);
});

test("Escape deselects the placement tool and prevents field creation", async ({
  page
}) => {
  await page.keyboard.press("Escape");
  await expect(
    page.getByRole("button", { name: "Full Waypoint" })
  ).toHaveAttribute("aria-pressed", "false");
  await page
    .getByLabel("Trajectory field. Click to add a waypoint.")
    .click({ position: { x: 80, y: 80 } });
  await expect(page.locator("body")).not.toHaveAttribute("data-mutated");
});

test("selecting a waypoint does not create another waypoint", async ({
  page
}) => {
  await page.locator('[data-waypoint-handle="translation"]').first().click();
  await expect(page.locator("body")).not.toHaveAttribute("data-mutated");
});

test("dragging a literal waypoint updates its pose expression", async ({
  page
}) => {
  const handle = page.locator('[data-waypoint-handle="translation"]').first();
  const bounds = await handle.boundingBox();
  expect(
    bounds,
    "the waypoint translation handle should be visible"
  ).not.toBeNull();
  const x = bounds.x + bounds.width / 2;
  const y = bounds.y + bounds.height / 2;
  await page.mouse.move(x, y);
  await page.mouse.down();
  await page.mouse.move(x + 35, y, { steps: 4 });
  await page.mouse.up();
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const mutation = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  expect(mutation.pose.exp).not.toBe("Pose2d(1 m, 1 m, 0 rad)");
  expect(mutation.pose.exp).toMatch(/^Pose2d\(.*0 rad\)$/);
});

test("panning the field does not create a waypoint", async ({ page }) => {
  const field = page.getByLabel("Trajectory field. Click to add a waypoint.");
  const bounds = await field.boundingBox();
  await page.mouse.move(bounds.x + 80, bounds.y + 80);
  await page.mouse.down();
  await page.mouse.move(bounds.x + 130, bounds.y + 110, { steps: 4 });
  await page.mouse.up();
  await expect(page.locator("body")).not.toHaveAttribute("data-mutated");
});

test("failed marker placement reports the error and keeps the tool active", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?fail=1");
  await page.getByRole("button", { name: "Event Marker", exact: true }).click();
  await page.locator('[data-event-target="waypoint"]').click();
  await expect(page.getByText("Unable to add event marker")).toBeVisible();
  await expect(page.locator('[data-event-target="waypoint"]')).toBeVisible();
});

test("marker placement is disabled during generation", async ({ page }) => {
  await page.goto("/tests/parity/workspace.html?running=1");
  await expect(
    page.getByRole("button", { name: "Event Marker", exact: true })
  ).toBeDisabled();
});

test("adding a maximum acceleration creates an expression-backed constraint", async ({
  page
}) => {
  await page.getByRole("button", { name: "Add constraint" }).click();
  await page.getByRole("menuitem", { name: "Max Acceleration" }).click();
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const body = await page.locator("body").getAttribute("data-mutation");
  expect(JSON.parse(body).data).toEqual({
    type: "MaxLinearAcceleration",
    max: { exp: "10 m / s^2", val: 10 }
  });
});

test("adding a stop point creates a single-waypoint constraint", async ({
  page
}) => {
  await page.getByRole("button", { name: "Add constraint" }).click();
  await page.getByRole("menuitem", { name: "Stop Point" }).click();
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const body = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  expect(body.data).toEqual({ type: "StopPoint" });
  expect(body.from).toEqual({ uuid: "waypoint" });
  expect(body).not.toHaveProperty("to");
});

test("the stop point field tool places a constraint with one click", async ({
  page
}) => {
  await page.getByRole("button", { name: "Stop Point" }).click();
  await page.locator('circle[r="0.24"]').click();
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const body = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  expect(body.data).toEqual({ type: "StopPoint" });
  expect(body.from).toEqual({ uuid: "waypoint" });
  expect(body).not.toHaveProperty("to");
});

test("editing a stop point changes one waypoint rather than a range", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?stop=1");
  await page.getByText("Stop Point", { exact: true }).first().click();
  const slider = page.getByRole("slider", { name: "", exact: true });
  await expect(slider).toHaveCount(1);
  await slider.press("End");
  await expect(page.locator("body")).toHaveAttribute(
    "data-mutation",
    JSON.stringify({ from: { uuid: "waypoint" }, to: null })
  );
});

test("point-at flip is sent to the server", async ({ page }) => {
  await page.goto("/tests/parity/workspace.html?point=1");
  await page.getByText("Point At", { exact: true }).first().click();
  await page.getByRole("checkbox", { name: "Flip" }).click();
  await expect(page.locator("body")).toHaveAttribute("data-mutated", "true");
  const body = JSON.parse(
    await page.locator("body").getAttribute("data-mutation")
  );
  expect(body.data.flip).toBe(true);
});

test("running trajectory remains selectable but editing is disabled", async ({
  page
}) => {
  await page.goto("/tests/parity/workspace.html?running=1");
  await page.getByText("Full Waypoint", { exact: true }).click();
  await expect(page.getByText("Waypoint 1", { exact: true })).toBeVisible();
  await expect(
    page
      .getByRole("complementary")
      .getByRole("button", { name: "Delete waypoint 1" })
  ).toBeDisabled();
  await expect(
    page.getByRole("button", { name: "Add constraint" })
  ).toBeDisabled();
  await expect(
    page.getByRole("button", { name: "Disable MaxLinearVelocity" })
  ).toBeDisabled();
  await expect(
    page.getByRole("button", { name: "Delete MaxLinearVelocity" })
  ).toBeDisabled();
  await expect(
    page.getByRole("button", { name: "Delete event marker Marker" })
  ).toBeDisabled();
  await page.keyboard.press("Delete");
  await expect(page.locator("body")).not.toHaveAttribute(
    "data-mutated",
    "true"
  );
  await page.getByRole("button", { name: "Options for Test path" }).click();
  await expect(page.getByRole("menuitem", { name: "Rename" })).toBeDisabled();
  await expect(page.getByRole("menuitem", { name: "Delete" })).toBeDisabled();
  await expect(page.getByRole("menuitem", { name: "Duplicate" })).toBeEnabled();
});
