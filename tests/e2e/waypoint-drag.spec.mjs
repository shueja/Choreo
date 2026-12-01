import { expect, test as base } from "@playwright/test";
import { spawn, spawnSync } from "node:child_process";
import { existsSync } from "node:fs";
import { resolve } from "node:path";
import { createInterface } from "node:readline";

const SERVER_START_TIMEOUT_MS = 15000;
const DRAG_DISTANCE_PX = 25;
const POSE_INPUT = { name: "Pose", exact: true };
const FIELD_LABEL = "Trajectory field. Double-click to add a waypoint.";
const CONVERT_LABEL = "Replace pose expression with evaluated values";
const BLOCKED_HINT = "Dragging is unavailable for pose expressions";
const NON_LITERAL_POSES = [
  {
    name: "arithmetic",
    expression: "Pose2d(1 m + 1 m, 2 m, 0 rad)"
  },
  {
    name: "transform chain",
    expression:
      "Pose2d(1 m, 2 m, 0 rad).TransformBy(Transform2d(1 m, 0 m, 0 rad))"
  }
];

function stopServer(server) {
  if (server.exitCode !== null || server.signalCode !== null) {
    return;
  }
  if (process.platform === "win32") {
    spawnSync("taskkill", ["/pid", String(server.pid), "/t", "/f"], {
      stdio: "ignore",
      windowsHide: true
    });
  } else {
    server.kill("SIGTERM");
  }
}

async function startServer() {
  const defaultBinary = resolve(
    "cpp/choreo_app/build-clangcl",
    process.platform === "win32" ? "choreo_server.exe" : "choreo_server"
  );
  const binary = resolve(process.env.CHOREO_SERVER_BIN || defaultBinary);
  const webRoot = resolve("dist");
  if (!existsSync(binary)) {
    throw new Error(`Build choreo_server or set CHOREO_SERVER_BIN: ${binary}`);
  }
  if (!existsSync(resolve(webRoot, "index.html"))) {
    throw new Error(
      "Build the frontend with pnpm build:web before running the UI tests."
    );
  }

  let server;
  if (process.platform === "win32") {
    const command = [
      "$ErrorActionPreference = 'Stop'",
      "Add-Type -Namespace ChoreoTest -Name Native -MemberDefinition '[System.Runtime.InteropServices.DllImport(\"kernel32.dll\")] public static extern uint SetErrorMode(uint mode);'",
      "$null = [ChoreoTest.Native]::SetErrorMode(0x8003)",
      "& $env:CHOREO_TEST_SERVER_BIN --web-root $env:CHOREO_TEST_WEB_ROOT --no-browser",
      "exit $LASTEXITCODE"
    ].join("; ");
    server = spawn(
      "powershell.exe",
      ["-NoProfile", "-NonInteractive", "-Command", command],
      {
        env: {
          ...process.env,
          CHOREO_TEST_SERVER_BIN: binary,
          CHOREO_TEST_WEB_ROOT: webRoot
        },
        stdio: ["ignore", "pipe", "pipe"],
        windowsHide: true
      }
    );
  } else {
    server = spawn(binary, ["--web-root", webRoot, "--no-browser"], {
      stdio: ["ignore", "pipe", "pipe"]
    });
  }

  let stderr = "";
  server.stderr.on("data", (chunk) => {
    stderr += chunk.toString();
  });
  try {
    const url = await new Promise((resolveReady, rejectReady) => {
      const timeout = setTimeout(
        () => rejectReady(new Error("Choreo server did not become ready")),
        SERVER_START_TIMEOUT_MS
      );
      const lines = createInterface({ input: server.stdout });
      const finish = (error, value) => {
        clearTimeout(timeout);
        lines.close();
        if (error) {
          rejectReady(error);
        } else {
          resolveReady(value);
        }
      };
      server.once("error", (error) => finish(error));
      server.once("exit", (code, signal) =>
        finish(new Error(`Choreo server exited (${code ?? signal}): ${stderr}`))
      );
      lines.on("line", (line) => {
        try {
          const record = JSON.parse(line);
          if (record.type === "ready" && typeof record.url === "string") {
            finish(null, record.url);
          }
        } catch {
          return;
        }
      });
    });
    return { server, url };
  } catch (error) {
    stopServer(server);
    throw error;
  }
}

const test = base.extend({
  appUrl: async ({ page }, use) => {
    const { server, url } = await startServer();
    try {
      await page.goto(url);
      await use(url);
    } finally {
      stopServer(server);
    }
  }
});

async function drag(page, locator, deltaX, deltaY) {
  const box = await locator.boundingBox();
  expect(box, "The waypoint marker must be visible").not.toBeNull();
  const x = box.x + box.width / 2;
  const y = box.y + box.height / 2;
  await page.mouse.move(x, y);
  await page.mouse.down();
  await page.mouse.move(x + deltaX, y + deltaY, { steps: 6 });
  await page.mouse.up();
}

async function waypoint(page) {
  return page.evaluate(async () => {
    const snapshot = await fetch("/api/v1/snapshot").then((response) =>
      response.json()
    );
    return snapshot.trajectories[0].params.waypoints[0];
  });
}

async function setPose(page, expression) {
  const input = page.getByRole("textbox", POSE_INPUT);
  if (!(await input.isVisible())) {
    await page.getByRole("button", { name: "Show pose expression" }).click();
  }
  await input.click();
  await input.press("ControlOrMeta+A");
  await input.fill(expression);
  await input.press("Enter");
  await expect
    .poll(async () => (await waypoint(page)).pose.exp)
    .toBe(expression);
}

test.beforeEach(async ({ page, appUrl }) => {
  await expect(page).toHaveURL(`${appUrl}/`);
  await page.getByRole("button", { name: "Add trajectory" }).first().click();
  const field = page.getByLabel(FIELD_LABEL);
  await expect(field).toBeVisible();
  const box = await field.boundingBox();
  expect(box, "The trajectory field must be visible").not.toBeNull();
  await page.mouse.dblclick(box.x + box.width * 0.6, box.y + box.height * 0.5);
  await expect(page.getByLabel("Waypoint 1 settings")).toBeVisible();
});

test("expression inputs use a smaller font than numeric inputs", async ({
  page
}) => {
  await page.getByRole("button", { name: "Show pose expression" }).click();
  const pose = page.getByRole("textbox", POSE_INPUT);
  const variableInitializer = page.getByRole("textbox", {
    name: "New variable initializer"
  });
  const samples = page.getByRole("textbox", { name: "Samples" });
  await expect(pose).toHaveCSS("font-size", "13px");
  await expect(variableInitializer).toHaveCSS("font-size", "13px");
  await expect(samples).toHaveCSS("font-size", "16px");
});

test("literal pose fields edit only the chosen coordinate", async ({
  page
}) => {
  const expression = "Pose2d(1 m, 2 m, 0.125 rad)";
  await setPose(page, expression);
  await page.getByRole("button", { name: "Hide pose expression" }).click();
  const x = page.getByRole("textbox", { name: "X (m)" });
  await x.fill("0");
  await x.press("Enter");
  await expect
    .poll(async () => (await waypoint(page)).pose.exp)
    .toBe("Pose2d(0 m, 2 m, 0.125 rad)");
  await expect
    .poll(async () => (await waypoint(page)).pose.val.translation.x)
    .toBe(0);
  await expect(page.getByRole("textbox", { name: "Y (m)" })).toHaveValue("2");
  await expect(
    page.getByRole("textbox", { name: "Heading (rad)" })
  ).toHaveValue("0.125");
});

test("heading field edits preserve the translation expression", async ({
  page
}) => {
  await setPose(page, "Pose2d(1 m, 2 m, 0 rad)");
  const heading = page.getByRole("textbox", { name: "Heading (rad)" });
  await heading.fill("-1.25");
  await heading.press("Enter");
  await expect
    .poll(async () => (await waypoint(page)).pose.exp)
    .toBe("Pose2d(1 m, 2 m, -1.25 rad)");
  await expect
    .poll(async () => (await waypoint(page)).pose.val.rotation.radians)
    .toBe(-1.25);
});

test("editing Y preserves the other literal formatting", async ({ page }) => {
  await setPose(page, "Pose2d(1.00 m, 2e0 m, 0.125 rad)");
  const y = page.getByRole("textbox", { name: "Y (m)" });
  await y.fill("3.5");
  await y.press("Enter");
  await expect
    .poll(async () => (await waypoint(page)).pose.exp)
    .toBe("Pose2d(1.00 m, 3.5 m, 0.125 rad)");
  await expect
    .poll(async () => (await waypoint(page)).pose.val.translation.y)
    .toBe(3.5);
});

test("rounded coordinate display does not change the stored pose", async ({
  page
}) => {
  const expression = "Pose2d(1 m, 4.1659999999999995 m, 0 rad)";
  await setPose(page, expression);
  const y = page.getByRole("textbox", { name: "Y (m)" });
  await expect(y).toHaveValue("4.166");
  await y.focus();
  await y.blur();
  expect((await waypoint(page)).pose.exp).toBe(expression);
});

test("coordinate inputs appear on separate expression-styled rows", async ({
  page
}) => {
  await page.getByRole("button", { name: "Show pose expression" }).click();
  const pose = page.getByRole("textbox", POSE_INPUT);
  const inputs = [
    page.getByRole("textbox", { name: "X (m)" }),
    page.getByRole("textbox", { name: "Y (m)" }),
    page.getByRole("textbox", { name: "Heading (rad)" })
  ];
  const fontSize = await pose.evaluate(
    (element) => getComputedStyle(element).fontSize
  );
  const boxes = await Promise.all(inputs.map((input) => input.boundingBox()));
  for (const input of inputs) {
    await expect(input).toHaveCSS("font-size", fontSize);
  }
  expect(boxes.every((box) => box !== null)).toBe(true);
  expect(boxes[1].y).toBeGreaterThan(boxes[0].y);
  expect(boxes[2].y).toBeGreaterThan(boxes[1].y);
});

test("invalid coordinate input is reported without changing the pose", async ({
  page
}) => {
  const before = (await waypoint(page)).pose.exp;
  const x = page.getByRole("textbox", { name: "X (m)" });
  await x.fill("12abc");
  await x.press("Enter");
  await expect(x).toHaveAttribute("aria-invalid", "true");
  await expect(page.getByText("Enter a finite number.")).toBeVisible();
  expect((await waypoint(page)).pose.exp).toBe(before);
  await x.focus();
  await x.press("Escape");
  await expect(x).toHaveAttribute("aria-invalid", "false");
  expect((await waypoint(page)).pose.exp).toBe(before);
});

test("formula poses stay intact and require explicit conversion for coordinate edits", async ({
  page
}) => {
  const expression = NON_LITERAL_POSES[0].expression;
  await setPose(page, expression);
  await expect(page.getByRole("textbox", { name: "X (m)" })).toBeDisabled();
  await expect(page.getByRole("textbox", { name: "Y (m)" })).toBeDisabled();
  await expect(
    page.getByRole("textbox", { name: "Heading (rad)" })
  ).toBeDisabled();
  await page.getByRole("button", { name: "Hide pose expression" }).click();
  await page.getByRole("button", { name: "Show pose expression" }).click();
  await expect(page.getByRole("textbox", POSE_INPUT)).toHaveValue(expression);
  expect((await waypoint(page)).pose.exp).toBe(expression);
  await page.getByRole("button", { name: CONVERT_LABEL }).click();
  await expect(page.getByRole("textbox", { name: "X (m)" })).toBeEnabled();
  await expect
    .poll(async () => (await waypoint(page)).pose.exp)
    .not.toBe(expression);
});

for (const marker of ["translation", "heading"]) {
  for (const poseType of ["literal", "protected"]) {
    test(`${marker} marker selects a ${poseType} waypoint on mouse down`, async ({
      page
    }) => {
      if (poseType === "protected") {
        await setPose(page, NON_LITERAL_POSES[0].expression);
      }
      const field = page.getByLabel(FIELD_LABEL);
      const bounds = await field.boundingBox();
      expect(bounds, "The trajectory field must be visible").not.toBeNull();
      await page.mouse.dblclick(
        bounds.x + bounds.width * 0.8,
        bounds.y + bounds.height * 0.65
      );
      await expect(page.getByLabel("Waypoint 2 settings")).toBeVisible();
      const originalExpression = (await waypoint(page)).pose.exp;
      const markerElement = field
        .locator(`[data-waypoint-handle="${marker}"]`)
        .first();
      const box = await markerElement.boundingBox();
      expect(box, "The first waypoint marker must be visible").not.toBeNull();
      await page.mouse.move(box.x + box.width / 2, box.y + box.height / 2);
      await page.mouse.down();
      await expect(page.getByLabel("Waypoint 1 settings")).toBeVisible();
      await page.mouse.up();
      expect((await waypoint(page)).pose.exp).toBe(originalExpression);
    });
  }
}

test("dragging an unselected waypoint selects and updates that waypoint", async ({
  page
}) => {
  const field = page.getByLabel(FIELD_LABEL);
  const bounds = await field.boundingBox();
  expect(bounds, "The trajectory field must be visible").not.toBeNull();
  await page.mouse.dblclick(
    bounds.x + bounds.width * 0.8,
    bounds.y + bounds.height * 0.65
  );
  await expect(page.getByLabel("Waypoint 2 settings")).toBeVisible();
  const before = await waypoint(page);
  await drag(
    page,
    field.locator('[data-waypoint-handle="translation"]').first(),
    DRAG_DISTANCE_PX,
    -DRAG_DISTANCE_PX
  );
  await expect(page.getByLabel("Waypoint 1 settings")).toBeVisible();
  await expect
    .poll(async () => (await waypoint(page)).pose.exp)
    .not.toBe(before.pose.exp);
});

test("constraint placement still uses waypoint targets", async ({ page }) => {
  const field = page.getByLabel(FIELD_LABEL);
  const bounds = await field.boundingBox();
  expect(bounds, "The trajectory field must be visible").not.toBeNull();
  await page.mouse.dblclick(
    bounds.x + bounds.width * 0.8,
    bounds.y + bounds.height * 0.65
  );
  await expect(page.getByLabel("Waypoint 2 settings")).toBeVisible();
  await page
    .getByRole("button", { name: "Heading Constraint", exact: true })
    .click();
  const targets = field.locator('circle[r="0.24"]');
  await expect(targets).toHaveCount(2);
  await targets.nth(0).click();
  await targets.nth(1).click();
  await expect
    .poll(async () =>
      page.evaluate(async () => {
        const snapshot = await fetch("/api/v1/snapshot").then((response) =>
          response.json()
        );
        return snapshot.trajectories[0].params.constraints.length;
      })
    )
    .toBe(1);
});

test("center marker drags a literal pose in both translation axes", async ({
  page
}) => {
  const field = page.getByLabel(FIELD_LABEL);
  const center = field.locator('[data-waypoint-handle="translation"]');
  const heading = field.locator('[data-waypoint-handle="heading"]');
  await expect(center).toHaveCount(1);
  await expect(heading).toHaveCount(1);
  await expect(field.locator('circle[style*="cursor"]')).toHaveCount(1);
  const before = await waypoint(page);
  const delta = await field.locator("svg > g").evaluate((frame, distance) => {
    const matrix = frame.getScreenCTM().inverse();
    const point = frame.ownerSVGElement.createSVGPoint();
    const start = point.matrixTransform(matrix);
    point.x = distance;
    point.y = -distance;
    const end = point.matrixTransform(matrix);
    return { x: end.x - start.x, y: end.y - start.y };
  }, DRAG_DISTANCE_PX);
  await drag(page, center, DRAG_DISTANCE_PX, -DRAG_DISTANCE_PX);
  await expect
    .poll(async () => (await waypoint(page)).pose.exp)
    .not.toBe(before.pose.exp);
  const after = await waypoint(page);
  expect(after.pose.val.translation.x).toBeGreaterThan(
    before.pose.val.translation.x
  );
  expect(after.pose.val.translation.y).toBeGreaterThan(
    before.pose.val.translation.y
  );
  expect(after.pose.val.translation.x).toBeCloseTo(
    Math.round((before.pose.val.translation.x + delta.x) * 10000) / 10000,
    8
  );
  expect(after.pose.val.translation.y).toBeCloseTo(
    Math.round((before.pose.val.translation.y + delta.y) * 10000) / 10000,
    8
  );
  expect(after.pose.val.rotation.radians).toBeCloseTo(
    before.pose.val.rotation.radians
  );
  expect(after.pose.exp).toMatch(
    /^Pose2d\(-?\d+(?:\.\d{1,4})? m, -?\d+(?:\.\d{1,4})? m, /
  );
});

test("heading triangle rotates a literal pose without rewriting its translation", async ({
  page
}) => {
  await setPose(page, "Pose2d(2.4384 m, 2 m, 0 rad)");
  const field = page.getByLabel(FIELD_LABEL);
  const centerBox = await field
    .locator('[data-waypoint-handle="translation"]')
    .boundingBox();
  const heading = field.locator('[data-waypoint-handle="heading"]');
  const headingBox = await heading.boundingBox();
  expect(centerBox).not.toBeNull();
  expect(headingBox).not.toBeNull();
  const centerX = centerBox.x + centerBox.width / 2;
  const centerY = centerBox.y + centerBox.height / 2;
  const headingX = headingBox.x + headingBox.width / 2;
  const headingY = headingBox.y + headingBox.height / 2;
  const before = await waypoint(page);
  const deltaX = centerX - (headingY - centerY) - headingX;
  const deltaY = centerY + (headingX - centerX) - headingY;
  const pointer = await field.locator("svg > g").evaluate(
    (frame, points) => {
      const matrix = frame.getScreenCTM().inverse();
      const point = frame.ownerSVGElement.createSVGPoint();
      point.x = points.x;
      point.y = points.y;
      const start = point.matrixTransform(matrix);
      point.x += points.dx;
      point.y += points.dy;
      const end = point.matrixTransform(matrix);
      return { start: { x: start.x, y: start.y }, end: { x: end.x, y: end.y } };
    },
    { x: headingX, y: headingY, dx: deltaX, dy: deltaY }
  );
  const centerPose = before.pose.val.translation;
  const startAngle = Math.atan2(
    pointer.start.y - centerPose.y,
    pointer.start.x - centerPose.x
  );
  const endAngle = Math.atan2(
    pointer.end.y - centerPose.y,
    pointer.end.x - centerPose.x
  );
  const angleDelta = Math.atan2(
    Math.sin(endAngle - startAngle),
    Math.cos(endAngle - startAngle)
  );
  await drag(page, heading, deltaX, deltaY);
  await expect
    .poll(async () => (await waypoint(page)).pose.exp)
    .not.toBe(before.pose.exp);
  const after = await waypoint(page);
  expect(after.pose.exp).toMatch(
    /^Pose2d\(2\.4384 m, 2 m, -?\d+(?:\.\d{1,4})? rad\)$/
  );
  expect(after.pose.val.translation.x).toBeCloseTo(
    before.pose.val.translation.x
  );
  expect(after.pose.val.translation.y).toBeCloseTo(
    before.pose.val.translation.y
  );
  expect(Math.abs(after.pose.val.rotation.radians)).toBeGreaterThan(0.1);
  expect(after.pose.val.rotation.radians).toBeCloseTo(
    Math.round((before.pose.val.rotation.radians + angleDelta) * 10000) / 10000,
    8
  );
});

for (const mode of [
  { name: "Translation waypoint", translation: "move", heading: "default" },
  { name: "Heading waypoint", translation: "default", heading: "crosshair" },
  { name: "Empty waypoint", translation: "default", heading: "default" },
  { name: "Full waypoint", translation: "move", heading: "crosshair" }
]) {
  test(`${mode.name} enables only its allowed markers`, async ({ page }) => {
    await page
      .getByLabel("Waypoint 1 settings")
      .getByRole("button", { name: mode.name, exact: true })
      .click();
    const field = page.getByLabel(FIELD_LABEL);
    const center = field.locator('[data-waypoint-handle="translation"]');
    const heading = field.locator('[data-waypoint-handle="heading"]');
    await expect(center).toHaveCSS("cursor", mode.translation);
    await expect(heading).toHaveCSS("cursor", mode.heading);
    const before = (await waypoint(page)).pose.exp;
    if (mode.translation === "default") {
      await drag(page, center, DRAG_DISTANCE_PX, 0);
      expect((await waypoint(page)).pose.exp).toBe(before);
    }
    if (mode.heading === "default") {
      await drag(page, heading, 0, -DRAG_DISTANCE_PX);
      expect((await waypoint(page)).pose.exp).toBe(before);
    }
  });
}

for (const sample of NON_LITERAL_POSES) {
  test(`${sample.name} pose cannot be dragged and can be converted explicitly`, async ({
    page
  }) => {
    await setPose(page, sample.expression);
    await expect(page.getByText(BLOCKED_HINT, { exact: false })).toBeVisible();
    const field = page.getByLabel(FIELD_LABEL);
    const center = field.locator('[data-waypoint-handle="translation"]');
    const heading = field.locator('[data-waypoint-handle="heading"]');
    await expect(center).toHaveCSS("cursor", "default");
    await expect(heading).toHaveCSS("cursor", "default");
    await drag(page, center, DRAG_DISTANCE_PX, -DRAG_DISTANCE_PX);
    expect((await waypoint(page)).pose.exp).toBe(sample.expression);
    await page.getByRole("button", { name: CONVERT_LABEL }).click();
    await expect
      .poll(async () => (await waypoint(page)).pose.exp)
      .toBe("Pose2d(2 m, 2 m, 0 rad)");
    await expect(center).toHaveCSS("cursor", "move");
    await expect(heading).toHaveCSS("cursor", "crosshair");
  });
}

for (const sample of [
  { name: "centimeters", expression: "Pose2d(100 cm, 2 m, 0 rad)" },
  { name: "degrees", expression: "Pose2d(1 m, 2 m, 90 deg)" }
]) {
  test(`a pose using ${sample.name} cannot be dragged until converted`, async ({
    page
  }) => {
    await setPose(page, sample.expression);
    await expect(page.getByText(BLOCKED_HINT, { exact: false })).toBeVisible();
    const field = page.getByLabel(FIELD_LABEL);
    const center = field.locator('[data-waypoint-handle="translation"]');
    const heading = field.locator('[data-waypoint-handle="heading"]');
    await expect(center).toHaveCSS("cursor", "default");
    await expect(heading).toHaveCSS("cursor", "default");
    await drag(page, center, DRAG_DISTANCE_PX, -DRAG_DISTANCE_PX);
    expect((await waypoint(page)).pose.exp).toBe(sample.expression);
    const before = (await waypoint(page)).pose.val;
    await page.getByRole("button", { name: CONVERT_LABEL }).click();
    await expect
      .poll(async () => (await waypoint(page)).pose.exp)
      .not.toBe(sample.expression);
    const after = await waypoint(page);
    expect(after.pose.exp).toMatch(/^Pose2d\([^,]+ m, [^,]+ m, [^)]+ rad\)$/);
    expect(after.pose.val.translation.x).toBeCloseTo(before.translation.x);
    expect(after.pose.val.translation.y).toBeCloseTo(before.translation.y);
    expect(after.pose.val.rotation.radians).toBeCloseTo(
      before.rotation.radians
    );
    await expect(center).toHaveCSS("cursor", "move");
    await expect(heading).toHaveCSS("cursor", "crosshair");
  });
}

test("a pose using a variable cannot be dragged", async ({ page }) => {
  await page.getByRole("combobox").first().click();
  await page.getByRole("option", { name: "Length", exact: true }).click();
  await page
    .getByRole("textbox", { name: "New variable name" })
    .fill("anchorLength");
  const initializer = page.getByRole("textbox", {
    name: "New variable initializer"
  });
  await initializer.click();
  await initializer.press("ControlOrMeta+A");
  await initializer.fill("3 m");
  await page.getByRole("button", { name: "Add variable" }).click();
  await expect(
    page.getByRole("textbox", { name: "Initializer for anchorLength" })
  ).toBeVisible();

  const expression = "Pose2d(anchorLength, 2 m, 0 rad)";
  await setPose(page, expression);
  await expect(page.getByText(BLOCKED_HINT, { exact: false })).toBeVisible();
  const field = page.getByLabel(FIELD_LABEL);
  const center = field.locator('[data-waypoint-handle="translation"]');
  await expect(center).toHaveCSS("cursor", "default");
  await expect(field.locator('[data-waypoint-handle="heading"]')).toHaveCSS(
    "cursor",
    "default"
  );
  await drag(page, center, DRAG_DISTANCE_PX, -DRAG_DISTANCE_PX);
  expect((await waypoint(page)).pose.exp).toBe(expression);
});

test("geometry variables do not appear on the trajectory field", async ({
  page
}) => {
  await page.getByRole("combobox").first().click();
  await page.getByRole("option", { name: "Pose2d", exact: true }).click();
  await page
    .getByRole("textbox", { name: "New variable name" })
    .fill("fieldTarget");
  const initializer = page.getByRole("textbox", {
    name: "New variable initializer"
  });
  await initializer.click();
  await initializer.press("ControlOrMeta+A");
  await initializer.fill("Pose2d(3 m, 2 m, 0 rad)");
  await page.getByRole("button", { name: "Add variable" }).click();
  await expect(
    page.getByRole("textbox", { name: "Initializer for fieldTarget" })
  ).toBeVisible();
  const field = page.getByLabel(FIELD_LABEL);
  await expect(
    field.locator("text").filter({ hasText: "fieldTarget" })
  ).toHaveCount(0);
  await expect(field.locator('circle[style*="cursor"]')).toHaveCount(1);
});

test("waypoint transform chains do not render as field overlays", async ({
  page
}) => {
  const expression = NON_LITERAL_POSES.find(
    (sample) => sample.name === "transform chain"
  ).expression;
  await setPose(page, expression);
  await expect(page.getByText(BLOCKED_HINT, { exact: false })).toBeVisible();
  const field = page.getByLabel(FIELD_LABEL);
  await expect(
    field.locator('line[stroke="var(--select-yellow)"]')
  ).toHaveCount(0);
  await expect(
    field.locator('[data-waypoint-handle="translation"]')
  ).toHaveCount(1);
  await expect(field.locator('[data-waypoint-handle="heading"]')).toHaveCount(
    1
  );
});

test("waypoints render without geometry analysis requests", async ({
  page
}) => {
  let analysisRequests = 0;
  await page.route("**/geometry-controls", (route) => {
    analysisRequests += 1;
    return route.abort();
  });
  await page.reload();
  await expect(page.getByLabel("Waypoint 1 settings")).toBeVisible();
  await expect(
    page.getByLabel(FIELD_LABEL).locator('[data-waypoint-handle="translation"]')
  ).toHaveCSS("cursor", "move");
  expect(analysisRequests).toBe(0);
});
