import { expect, test } from "@playwright/test";
import { mkdir, readFile } from "node:fs/promises";
import { dirname, join } from "node:path";

const serverUrl = process.env.CHOREO_PARITY_SERVER;
test.skip(!serverUrl, "Set CHOREO_PARITY_SERVER to an isolated native server.");

test("authors, generates, plays, saves, and reopens a trajectory", async ({
  page
}, testInfo) => {
  await page.goto(serverUrl);
  page.on("dialog", (dialog) => void dialog.accept());
  await page.getByRole("button", { name: "Main Menu" }).click();
  await page.getByText("New Project", { exact: true }).click();
  await expect(page.getByText("Select or add a trajectory")).toBeVisible();
  await page.getByRole("button", { name: "Main Menu" }).click();
  await page.getByText("Document Settings", { exact: true }).click();
  await expect(
    page.getByRole("textbox", { name: "Traction acceleration limit" })
  ).toHaveValue("11.772 m/s²");
  const motorLimit = page.getByRole("textbox", {
    name: "Motor acceleration limit"
  });
  const previousMotorLimit = await motorLimit.inputValue();
  await page.getByRole("textbox", { name: "Mass", exact: true }).fill("110 kg");
  await expect(motorLimit).not.toHaveValue(previousMotorLimit);
  await page.getByRole("textbox", { name: "Mass", exact: true }).fill("0 kg");
  await expect(page.getByText(/Robot metrics unavailable:/)).toBeVisible();
  await page.getByRole("button", { name: "Cancel", exact: true }).click();
  await page
    .getByRole("complementary")
    .getByRole("button", { name: "Add trajectory" })
    .click();

  const trajectoryName = await page
    .getByRole("tablist", { name: "Studios" })
    .getByRole("tab")
    .first()
    .innerText();
  expect(trajectoryName).toBe("NewPath");
  await page
    .getByRole("button", { name: `Options for ${trajectoryName}` })
    .click();
  await page.getByRole("menuitem", { name: "Path Config" }).click();
  const interval = page.getByRole("textbox", { name: "Target interval" });
  await interval.fill("0 s");
  await interval.press("Enter");
  await expect(interval).toHaveAttribute("aria-invalid", "true");
  await interval.fill("40 ms");
  await interval.press("Enter");
  await expect
    .poll(async () => {
      const response = await page.request.get(`${serverUrl}/api/v1/snapshot`);
      const snapshot = await response.json();
      return snapshot.trajectories[0].params.targetDt;
    })
    .toEqual({ exp: "40 ms", val: 0.04 });
  await page.getByRole("button", { name: "Close", exact: true }).click();

  const field = page.getByLabel("Trajectory field. Click to add a waypoint.");
  await field.click({ position: { x: 200, y: 400 } });
  await expect(
    page.getByRole("complementary").getByRole("button", {
      name: "Delete waypoint 1"
    })
  ).toBeVisible();
  await field.click({ position: { x: 450, y: 400 } });
  await expect(
    page.getByRole("complementary").getByRole("button", {
      name: "Delete waypoint 2"
    })
  ).toBeVisible();
  const xInput = page.getByRole("textbox", { name: "X (m)" });
  const editedX = Number((Number(await xInput.inputValue()) + 0.25).toFixed(3));
  await xInput.fill(String(editedX));
  await xInput.press("Enter");
  await expect(xInput).toHaveValue(String(editedX));
  const poseVariable = page.getByRole("combobox", { name: "Pose variable" });
  await expect(poseVariable).toBeEnabled();
  await poseVariable.fill("pickup");
  await page.getByRole("option", { name: 'Add this pose as "pickup"' }).click();
  await expect
    .poll(async () => {
      const response = await page.request.get(`${serverUrl}/api/v1/snapshot`);
      const snapshot = await response.json();
      return snapshot.trajectories[0].params.waypoints[1].pose.exp;
    })
    .toBe("pickup");

  await page.getByRole("button", { name: "Event Marker", exact: true }).click();
  await page.locator("[data-event-target]").first().click();
  await expect(page.getByText("Marker 1", { exact: true })).toBeVisible();
  await page
    .getByRole("combobox", { name: "Command type", exact: true })
    .click();
  await page.getByRole("option", { name: "Sequence" }).click();
  await page.getByRole("button", { name: "Add subcommand" }).click();
  await expect(
    page.getByRole("textbox", { name: "Command name" })
  ).toBeVisible();
  await page.getByRole("combobox", { name: "Command type root.0" }).click();
  await page.getByRole("option", { name: "Wait" }).click();
  const waitTime = page.getByRole("textbox", { name: "Wait time" });
  await expect(waitTime).toBeVisible();
  await waitTime.fill("1.5 s");
  await waitTime.press("Enter");
  await expect
    .poll(async () => {
      const response = await page.request.get(`${serverUrl}/api/v1/snapshot`);
      const snapshot = await response.json();
      return snapshot.trajectories[0].events[0].event?.data?.commands?.[0]?.data
        ?.waitTime;
    })
    .toEqual({ exp: "1.5 s", val: 1.5 });
  await page.getByRole("button", { name: "Generate trajectory" }).click();
  await expect(page.locator("[data-event-marker]")).toHaveCount(1, {
    timeout: 60000
  });
  await expect(page.locator("[data-slider-waypoint]")).toHaveCount(2);
  await expect(page.locator("[data-slider-marker]")).toHaveCount(1);
  await page.getByRole("button", { name: "Play path animation" }).click();
  await expect(
    page.getByRole("button", { name: "Pause path animation" })
  ).toBeVisible();

  const projectPath = testInfo.outputPath("Smoke.chor");
  await mkdir(dirname(projectPath), { recursive: true });
  const result = await page.evaluate(async (path) => {
    const socket = new WebSocket(
      location.origin.replace("http", "ws") + "/api/v1/events"
    );
    const events = [];
    await new Promise((resolve, reject) => {
      socket.onopen = resolve;
      socket.onerror = reject;
    });
    socket.onmessage = (event) => events.push(JSON.parse(event.data));
    try {
      async function operation(endpoint, body) {
        const response = await fetch(endpoint, {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify(body)
        });
        if (!response.ok) {
          throw new Error(await response.text());
        }
        const accepted = await response.json();
        for (let attempt = 0; attempt < 200; attempt++) {
          const event = events.find(
            (item) =>
              item.type === "session.operation" &&
              item.operationId === accepted.operationId &&
              item.status !== "running"
          );
          if (event) {
            if (event.status !== "succeeded") {
              throw new Error(JSON.stringify(event));
            }
            return;
          }
          await new Promise((resolve) => setTimeout(resolve, 50));
        }
        throw new Error(`Timed out waiting for ${endpoint}`);
      }
      await operation("/api/v1/session/save", { projectPath: path });
      await operation("/api/v1/session/open", { source: "path", path });
      const response = await fetch("/api/v1/snapshot");
      if (!response.ok) {
        throw new Error(await response.text());
      }
      return await response.json();
    } finally {
      socket.close();
    }
  }, projectPath);
  expect(result.trajectories).toHaveLength(1);
  expect(result.trajectories[0].params.waypoints).toHaveLength(2);
  expect(
    result.trajectories[0].params.waypoints[1].pose.val.translation.x
  ).toBe(editedX);
  expect(result.trajectories[0].params.waypoints[1].pose.exp).toBe("pickup");
  expect(
    Object.values(result.project.variables.variables).find(
      (variable) => variable.name === "pickup"
    )?.type
  ).toBe("Pose2d");
  expect(result.trajectories[0].events).toHaveLength(1);
  expect(result.trajectories[0].events[0].event).toEqual({
    type: "sequential",
    data: {
      commands: [
        { type: "wait", data: { waitTime: { exp: "1.5 s", val: 1.5 } } }
      ]
    }
  });
  expect(
    result.trajectories[0].output.trajectory.samples.length
  ).toBeGreaterThan(1);
  await expect(page.getByText("Marker 1", { exact: true })).toBeVisible();
  await expect(page.locator("[data-event-marker]")).toHaveCount(1);
  await expect(
    page.getByRole("slider", { name: "Path animation time" })
  ).toBeEnabled();

  const originalWaypointIds = result.trajectories[0].params.waypoints.map(
    (waypoint) => waypoint.uuid
  );
  await page.getByLabel("Reorder waypoint 1").focus();
  await page.keyboard.press("Space");
  await page.keyboard.press("ArrowDown");
  await page.keyboard.press("Space");
  await expect
    .poll(async () => {
      const response = await page.request.get(`${serverUrl}/api/v1/snapshot`);
      const snapshot = await response.json();
      return snapshot.trajectories[0].params.waypoints.map(
        (waypoint) => waypoint.uuid
      );
    })
    .toEqual([...originalWaypointIds].reverse());

  await expect(page.getByLabel("Reorder waypoint 1")).toHaveAttribute(
    "data-rfd-draggable-id",
    originalWaypointIds[1]
  );
  await page.getByLabel("Reorder waypoint 1").click();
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
  let pastedWaypoints;
  await expect
    .poll(async () => {
      const response = await page.request.get(`${serverUrl}/api/v1/snapshot`);
      const snapshot = await response.json();
      pastedWaypoints = snapshot.trajectories[0].params.waypoints;
      return pastedWaypoints.length;
    })
    .toBe(3);
  expect(pastedWaypoints[0].pose.exp).toBe("pickup");
  expect(pastedWaypoints[1].pose).toEqual(pastedWaypoints[0].pose);
  expect(pastedWaypoints[1].uuid).not.toBe(pastedWaypoints[0].uuid);
  await expect(page.getByLabel("Reorder waypoint 3")).toBeVisible();
  await page.evaluate(() => {
    const clipboard = new DataTransfer();
    clipboard.setData(
      "text/plain",
      JSON.stringify({
        dataType: "choreo/waypoint",
        x: { exp: "1 m + 2 m", val: 3 },
        y: { exp: "2 m", val: 2 },
        heading: { exp: "90 deg", val: Math.PI / 2 },
        intervals: 10,
        split: false,
        fixTranslation: true,
        fixHeading: true,
        overrideIntervals: false
      })
    );
    window.dispatchEvent(
      new ClipboardEvent("paste", {
        clipboardData: clipboard,
        cancelable: true
      })
    );
  });
  await expect
    .poll(async () => {
      const response = await page.request.get(`${serverUrl}/api/v1/snapshot`);
      pastedWaypoints = (await response.json()).trajectories[0].params
        .waypoints;
      return pastedWaypoints.length;
    })
    .toBe(4);
  const referenceWaypoint = pastedWaypoints.find((waypoint) =>
    waypoint.pose.exp.startsWith("Pose2d((1 m + 2 m)")
  );
  expect(referenceWaypoint.pose.val.translation).toEqual({ x: 3, y: 2 });
  expect(referenceWaypoint.pose.val.rotation.radians).toBeCloseTo(Math.PI / 2);
  await expect(page.getByLabel("Reorder waypoint 4")).toBeVisible();
  await page.evaluate(() => {
    const clipboard = new DataTransfer();
    clipboard.setData(
      "text/plain",
      JSON.stringify({
        dataType: "choreo/waypoint",
        x: { exp: "unknownLegacyFunction(1 m)", val: 1 },
        y: { exp: "2 m", val: 2 },
        heading: { exp: "0 rad", val: 0 },
        intervals: 10,
        split: false,
        fixTranslation: true,
        fixHeading: true,
        overrideIntervals: false
      })
    );
    window.dispatchEvent(
      new ClipboardEvent("paste", {
        clipboardData: clipboard,
        cancelable: true
      })
    );
  });
  await expect(page.getByRole("alert")).toBeVisible();
  const afterInvalidPaste = await (
    await page.request.get(`${serverUrl}/api/v1/snapshot`)
  ).json();
  expect(afterInvalidPaste.trajectories[0].params.waypoints).toHaveLength(4);
  const finalWaypointIds = pastedWaypoints.map((waypoint) => waypoint.uuid);

  const javaDirectory = join(
    dirname(projectPath),
    "src",
    "main",
    "java",
    "frc",
    "robot"
  );
  await mkdir(javaDirectory, { recursive: true });
  const current = await (
    await page.request.get(`${serverUrl}/api/v1/snapshot`)
  ).json();
  const codegenSettings = await page.request.patch(
    `${serverUrl}/api/v1/projects/${current.project.uuid}`,
    {
      headers: {
        "If-Match": `"revision-${current.revision}"`,
        "Idempotency-Key": crypto.randomUUID(),
        "Content-Type": "application/merge-patch+json"
      },
      data: {
        codegen: {
          root: "src/main/java/frc/robot",
          genVars: true,
          genTrajData: true,
          useChoreoLib: false
        }
      }
    }
  );
  expect(codegenSettings.ok()).toBe(true);

  const prepared = await page.evaluate(async () => {
    const socket = new WebSocket(
      location.origin.replace("http", "ws") + "/api/v1/events"
    );
    const events = [];
    await new Promise((resolve, reject) => {
      socket.onopen = resolve;
      socket.onerror = reject;
    });
    socket.onmessage = (event) => events.push(JSON.parse(event.data));
    try {
      async function shutdown(body) {
        const response = await fetch("/api/v1/session/shutdown", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify(body)
        });
        if (!response.ok) {
          throw new Error(await response.text());
        }
        const accepted = await response.json();
        for (let attempt = 0; attempt < 200; attempt++) {
          const event = events.find(
            (item) =>
              item.type === "session.operation" &&
              item.operationId === accepted.operationId &&
              item.status !== "running"
          );
          if (event) {
            if (event.status !== "succeeded") {
              throw new Error(JSON.stringify(event));
            }
            return { accepted, event };
          }
          await new Promise((resolve) => setTimeout(resolve, 50));
        }
        throw new Error("Timed out waiting for shutdown");
      }
      const { accepted, event } = await shutdown({ prepare: true });
      const snapshot = await (await fetch("/api/v1/snapshot")).json();
      const status = await (await fetch("/api/v1/session/status")).json();
      const generated = await fetch(
        `/api/v1/projects/${snapshot.project.uuid}/java-codegen`,
        {
          method: "POST",
          headers: {
            "Content-Type": "application/json",
            "If-Match": `"revision-${snapshot.revision}"`
          },
          body: JSON.stringify({
            projectDirectory: status.projectDirectory,
            obsoleteRoots: []
          })
        }
      );
      if (!generated.ok) {
        throw new Error(await generated.text());
      }
      await shutdown({ resumeOperationId: accepted.operationId, finish: true });
      return { event, snapshot, status };
    } finally {
      socket.close();
    }
  });
  expect(prepared.status.open).toBe(true);
  expect(prepared.status.projectDirectory).toBe(dirname(projectPath));
  expect(prepared.snapshot.revision).toBe(prepared.event.revision);
  expect(
    prepared.snapshot.trajectories[0].params.waypoints.map(
      (waypoint) => waypoint.uuid
    )
  ).toEqual(finalWaypointIds);
  expect(
    prepared.snapshot.trajectories[0].output.trajectory.samples.length
  ).toBeGreaterThan(1);
  expect(
    await readFile(join(javaDirectory, "ChoreoVars.java"), "utf8")
  ).toContain("package frc.robot;");
  expect(
    await readFile(join(javaDirectory, "ChoreoTraj.java"), "utf8")
  ).toContain(`public static final ChoreoTraj ${trajectoryName}`);
});

test("duplicating a trajectory repeatedly keeps names unique and selection unchanged", async ({
  page
}) => {
  await page.goto(serverUrl);
  page.on("dialog", (dialog) => void dialog.accept());
  await page.getByRole("button", { name: "Main Menu" }).click();
  await page.getByText("New Project", { exact: true }).click();
  await expect(page.getByText("Select or add a trajectory")).toBeVisible();
  await page
    .getByRole("complementary")
    .getByRole("button", { name: "Add trajectory" })
    .click();
  const original = page.getByRole("tab", { name: "NewPath", exact: true });
  await expect(original).toHaveAttribute("aria-selected", "true");
  await page.getByRole("button", { name: "Duplicate trajectory" }).click();
  await expect(
    page.getByRole("tab", { name: "NewPath_copy1", exact: true })
  ).toBeVisible();
  await expect(original).toHaveAttribute("aria-selected", "true");
  await page.getByRole("button", { name: "Duplicate trajectory" }).click();
  await expect(
    page.getByRole("tab", { name: "NewPath_copy2", exact: true })
  ).toBeVisible();
  await expect(original).toHaveAttribute("aria-selected", "true");
});
