import { expect, test } from "@playwright/test";

test.beforeEach(async ({ page }) => {
  await page.goto("/tests/parity/desktop-close.html");
});

test("successful shutdown closes only after cleanup", async ({ page }) => {
  const calls = await page.evaluate(async () => {
    const { DesktopCloseController } =
      await import("/src/document/DesktopCloseController.ts");
    const calls = [];
    const controller = new DesktopCloseController({
      shutdown: async (discard) => calls.push(`shutdown:${discard}`),
      confirmDiscard: async () => {
        calls.push("confirm");
        return false;
      },
      confirmForce: async () => false,
      close: async () => calls.push("close")
    });
    await controller.requestClose();
    return calls;
  });
  expect(calls).toEqual(["shutdown:false", "close"]);
});

test("save failure keeps the window open when discard is declined", async ({
  page
}) => {
  const calls = await page.evaluate(async () => {
    const { DesktopCloseController } =
      await import("/src/document/DesktopCloseController.ts");
    const calls = [];
    const controller = new DesktopCloseController({
      shutdown: async () => {
        calls.push("shutdown");
        throw new Error("Save failed");
      },
      confirmDiscard: async (error) => {
        calls.push(error);
        return false;
      },
      confirmForce: async () => false,
      close: async () => calls.push("close")
    });
    await controller.requestClose();
    return calls;
  });
  expect(calls).toEqual(["shutdown", "Save failed"]);
});

test("confirmed discard retries cleanup before closing", async ({ page }) => {
  const calls = await page.evaluate(async () => {
    const { DesktopCloseController } =
      await import("/src/document/DesktopCloseController.ts");
    const calls = [];
    const controller = new DesktopCloseController({
      shutdown: async (discard) => {
        calls.push(`shutdown:${discard}`);
        if (!discard) {
          throw new Error("Save failed");
        }
      },
      confirmDiscard: async () => true,
      confirmForce: async () => false,
      close: async () => calls.push("close")
    });
    await controller.requestClose();
    return calls;
  });
  expect(calls).toEqual(["shutdown:false", "shutdown:true", "close"]);
});

test("a changed session is not discarded after a stale picker", async ({
  page
}) => {
  const calls = await page.evaluate(async () => {
    const { DesktopCloseController } =
      await import("/src/document/DesktopCloseController.ts");
    const { SessionOperationError } =
      await import("/src/document/ServerSessionStore.ts");
    const calls = [];
    const controller = new DesktopCloseController({
      shutdown: async () => {
        calls.push("shutdown");
        throw new SessionOperationError("SESSION_CHANGED", "Project changed");
      },
      confirmDiscard: async () => {
        calls.push("confirm");
        return true;
      },
      confirmForce: async () => false,
      close: async () => calls.push("close")
    });
    try {
      await controller.requestClose();
    } catch (error) {
      calls.push(error.message);
    }
    return calls;
  });
  expect(calls).toEqual(["shutdown", "Project changed"]);
});

test("cleanup failure requires separate confirmation to force exit", async ({
  page
}) => {
  const calls = await page.evaluate(async () => {
    const { DesktopCloseController } =
      await import("/src/document/DesktopCloseController.ts");
    const calls = [];
    const controller = new DesktopCloseController({
      shutdown: async (discard) => {
        calls.push(`shutdown:${discard}`);
        throw new Error(discard ? "Disconnected" : "Save failed");
      },
      confirmDiscard: async () => true,
      confirmForce: async (error) => {
        calls.push(error);
        return false;
      },
      close: async () => calls.push("close")
    });
    await controller.requestClose();
    return calls;
  });
  expect(calls).toEqual(["shutdown:false", "shutdown:true", "Disconnected"]);
});

test("repeated close requests do not start concurrent shutdowns", async ({
  page
}) => {
  const calls = await page.evaluate(async () => {
    const { DesktopCloseController } =
      await import("/src/document/DesktopCloseController.ts");
    const calls = [];
    let finish;
    const pending = new Promise((resolve) => {
      finish = resolve;
    });
    const controller = new DesktopCloseController({
      shutdown: async () => {
        calls.push("shutdown");
        await pending;
      },
      confirmDiscard: async () => false,
      confirmForce: async () => false,
      close: async () => calls.push("close")
    });
    const first = controller.requestClose();
    await controller.requestClose();
    finish();
    await first;
    return calls;
  });
  expect(calls).toEqual(["shutdown", "close"]);
});
