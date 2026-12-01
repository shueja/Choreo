import { expect, test } from "@playwright/test";

test("reopening the same project accepts its new lower revision", async ({
  page
}) => {
  let socket;
  let revision = 9;
  await page.routeWebSocket("**/api/v1/events", (ws) => {
    socket = ws;
  });
  await page.route("**/api/v1/**", async (route) => {
    const snapshot = route.request().url().endsWith("/snapshot");
    await route.fulfill({
      json: snapshot
        ? { revision, project: { uuid: "project" }, trajectories: [] }
        : { open: true, projectId: "project", revision, generations: [] }
    });
  });
  await page.goto("/tests/parity/shutdown.html");
  await expect(page.getByTestId("session-revision")).toHaveText("9");
  revision = 0;
  socket.send(
    JSON.stringify({
      type: "session.operation",
      operation: "open",
      operationId: "open",
      status: "succeeded",
      revision
    })
  );
  await expect(page.getByTestId("session-revision")).toHaveText("0");
});

test("an old in-flight snapshot cannot replace a reopened session", async ({
  page
}) => {
  let socket;
  let revision = 9;
  let releaseSnapshot;
  let snapshotRequested;
  const requested = new Promise((resolve) => {
    snapshotRequested = resolve;
  });
  const released = new Promise((resolve) => {
    releaseSnapshot = resolve;
  });
  let first = true;
  await page.routeWebSocket("**/api/v1/events", (ws) => {
    socket = ws;
  });
  await page.route("**/api/v1/**", async (route) => {
    const snapshot = route.request().url().endsWith("/snapshot");
    if (snapshot && first) {
      first = false;
      snapshotRequested();
      await released;
      await route.fulfill({
        json: { revision: 9, project: { uuid: "project" }, trajectories: [] }
      });
      return;
    }
    await route.fulfill({
      json: snapshot
        ? { revision, project: { uuid: "project" }, trajectories: [] }
        : { open: true, projectId: "project", revision, generations: [] }
    });
  });
  await page.goto("/tests/parity/shutdown.html");
  await requested;
  revision = 0;
  socket.send(
    JSON.stringify({
      type: "session.operation",
      operation: "open",
      operationId: "open",
      status: "succeeded",
      revision
    })
  );
  await expect(page.getByTestId("session-event")).toHaveText(
    "session.operation"
  );
  releaseSnapshot();
  await expect(page.getByTestId("session-revision")).toHaveText("0");
});
