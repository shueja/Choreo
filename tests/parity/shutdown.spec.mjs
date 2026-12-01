import { expect, test } from "@playwright/test";

async function setup(page, completion, prepared = false) {
  let socket;
  await page.routeWebSocket("**/api/v1/events", (ws) => {
    socket = ws;
  });
  await page.route("**/api/v1/**", async (route) => {
    if (route.request().url().endsWith("/session/shutdown")) {
      const body = route.request().postDataJSON();
      const operationId = body.resumeOperationId ? "shutdown-2" : "shutdown-1";
      await completion(socket, body, operationId);
      await route.fulfill({ json: { operationId } });
    } else if (prepared && route.request().url().endsWith("/snapshot")) {
      await route.fulfill({
        json: { revision: 3, project: { uuid: "project" }, trajectories: [] }
      });
    } else if (prepared) {
      await route.fulfill({
        json: {
          open: true,
          projectId: "project",
          revision: 3,
          projectDirectory: "/projects",
          dirty: false,
          persistenceBlocked: false,
          generations: []
        }
      });
    } else {
      await route.fulfill({
        json: {
          open: false,
          projectId: null,
          revision: null,
          dirty: false,
          persistenceBlocked: false,
          generations: []
        }
      });
    }
  });
  await page.goto("/tests/parity/shutdown.html");
  await expect(
    page.getByRole("button", { name: "Close", exact: true })
  ).toBeEnabled();
}

test("shutdown handles completion before the HTTP response", async ({
  page
}) => {
  await setup(page, async (socket) => {
    socket.send(
      JSON.stringify({
        type: "session.operation",
        operationId: "shutdown-1",
        operation: "shutdown",
        status: "succeeded"
      })
    );
    await new Promise((resolve) => setTimeout(resolve, 100));
  });
  await page.getByRole("button", { name: "Close", exact: true }).click();
  await expect(page.locator("output")).toHaveText("closed");
});

test("shutdown displays a save failure", async ({ page }) => {
  await setup(page, async (socket) => {
    socket.send(
      JSON.stringify({
        type: "session.operation",
        operationId: "shutdown-1",
        operation: "shutdown",
        status: "failed",
        error: { code: "SAVE_FAILED", message: "Save failed" }
      })
    );
  });
  await page.getByRole("button", { name: "Close", exact: true }).click();
  await expect(page.locator("output")).toHaveText("Save failed");
});

test("shutdown handles completion after the HTTP response", async ({
  page
}) => {
  await setup(page, async (socket) => {
    setTimeout(() => {
      socket.send(
        JSON.stringify({
          type: "session.operation",
          operationId: "shutdown-1",
          operation: "shutdown",
          status: "succeeded"
        })
      );
    }, 100);
  });
  await page.getByRole("button", { name: "Close", exact: true }).click();
  await expect(page.locator("output")).toHaveText("closed");
});

test("shutdown reports disconnection while waiting for completion", async ({
  page
}) => {
  await setup(page, async (socket) => {
    setTimeout(() => socket.close(), 100);
  });
  await page.getByRole("button", { name: "Close", exact: true }).click();
  await expect(page.locator("output")).toHaveText(
    "Connection lost while closing the application."
  );
});

test("stopping the session rejects a pending shutdown", async ({ page }) => {
  await setup(page, async () => {});
  await page.getByRole("button", { name: "Close", exact: true }).click();
  await expect(page.locator("output")).toHaveText("waiting");
  await page.getByRole("button", { name: "Disconnect" }).click();
  await expect(page.locator("output")).toHaveText(
    "Connection lost while closing the application."
  );
});

test("shutdown reports disconnection even if the stream reconnects before the response", async ({
  page
}) => {
  await setup(page, async (socket) => {
    socket.close();
    await new Promise((resolve) => setTimeout(resolve, 1000));
  });
  await page.getByRole("button", { name: "Close", exact: true }).click();
  await expect(page.locator("output")).toHaveText(
    "Connection lost while closing the application."
  );
});

test("shutdown resumes with the path selected in the desktop picker", async ({
  page
}) => {
  const requests = [];
  await setup(page, async (socket, body, operationId) => {
    requests.push(body);
    socket.send(
      JSON.stringify({
        type: "session.operation",
        operationId,
        operation: "shutdown",
        status: body.requestSavePath ? "needs_save_path" : "succeeded"
      })
    );
  });
  await page.getByRole("button", { name: "Close with save path" }).click();
  await expect(page.locator("output")).toHaveText("closed");
  expect(requests).toEqual([
    { discard: false, requestSavePath: true },
    { resumeOperationId: "shutdown-1", projectPath: "/projects/selected.chor" }
  ]);
});

test("cancelling the desktop picker resumes shutdown without saving", async ({
  page
}) => {
  const requests = [];
  await setup(page, async (socket, body, operationId) => {
    requests.push(body);
    socket.send(
      JSON.stringify({
        type: "session.operation",
        operationId,
        operation: "shutdown",
        status: body.requestSavePath ? "needs_save_path" : "succeeded"
      })
    );
  });
  await page.getByRole("button", { name: "Cancel save path" }).click();
  await expect(page.locator("output")).toHaveText("closed");
  expect(requests).toEqual([
    { discard: false, requestSavePath: true },
    { resumeOperationId: "shutdown-1", discard: true }
  ]);
});

test("final code generation uses the saved snapshot before shutdown finishes", async ({
  page
}) => {
  const requests = [];
  await setup(
    page,
    async (socket, body, operationId) => {
      requests.push(body);
      socket.send(
        JSON.stringify({
          type: "session.operation",
          operationId,
          operation: "shutdown",
          status: body.requestSavePath ? "needs_save_path" : "succeeded",
          ...(body.prepare && !body.requestSavePath ? { revision: 3 } : {})
        })
      );
    },
    true
  );
  await page
    .getByRole("button", { name: "Close with final generation" })
    .click();
  await expect(page.locator("output")).toHaveText("closed");
  expect(
    JSON.parse(await page.locator("body").getAttribute("data-final-snapshot"))
  ).toEqual({
    directory: "/projects",
    snapshot: { revision: 3, project: { uuid: "project" }, trajectories: [] }
  });
  expect(requests).toEqual([
    { discard: false, requestSavePath: true, prepare: true },
    {
      resumeOperationId: "shutdown-1",
      projectPath: "/projects/selected.chor",
      prepare: true
    },
    { resumeOperationId: "shutdown-1", finish: true }
  ]);
});

test("failed final code generation leaves shutdown unfinished", async ({
  page
}) => {
  const requests = [];
  await setup(
    page,
    async (socket, body, operationId) => {
      requests.push(body);
      socket.send(
        JSON.stringify({
          type: "session.operation",
          operationId,
          operation: "shutdown",
          status: body.requestSavePath ? "needs_save_path" : "succeeded",
          ...(body.prepare && !body.requestSavePath ? { revision: 3 } : {})
        })
      );
    },
    true
  );
  await page
    .getByRole("button", { name: "Close with failed generation" })
    .click();
  await expect(page.locator("output")).toHaveText("Java write failed");
  expect(requests).toHaveLength(2);
});

test("a changed final snapshot is not generated or closed", async ({
  page
}) => {
  const requests = [];
  await setup(
    page,
    async (socket, body, operationId) => {
      requests.push(body);
      socket.send(
        JSON.stringify({
          type: "session.operation",
          operationId,
          operation: "shutdown",
          status: body.requestSavePath ? "needs_save_path" : "succeeded",
          ...(body.prepare && !body.requestSavePath ? { revision: 2 } : {})
        })
      );
    },
    true
  );
  await page
    .getByRole("button", { name: "Close with final generation" })
    .click();
  await expect(page.locator("output")).toHaveText(
    "The project changed while closing."
  );
  await expect(page.locator("body")).not.toHaveAttribute("data-final-snapshot");
  expect(requests).toHaveLength(2);
});

test("a prepared shutdown without a revision cannot close an open project", async ({
  page
}) => {
  const requests = [];
  await setup(
    page,
    async (socket, body, operationId) => {
      requests.push(body);
      socket.send(
        JSON.stringify({
          type: "session.operation",
          operationId,
          operation: "shutdown",
          status: body.requestSavePath ? "needs_save_path" : "succeeded"
        })
      );
    },
    true
  );
  await page
    .getByRole("button", { name: "Close with final generation" })
    .click();
  await expect(page.locator("output")).toHaveText(
    "The project changed while closing."
  );
  await expect(page.locator("body")).not.toHaveAttribute("data-final-snapshot");
  expect(requests).toHaveLength(2);
});
