import { expect, test } from "@playwright/test";

test.beforeEach(async ({ page }) => {
  await page.goto("/tests/parity/robot-config.html", {
    waitUntil: "domcontentloaded"
  });
});

test("editing mass preserves the expression for server evaluation", async ({
  page
}) => {
  await page.getByLabel("Mass", { exact: true }).fill("robot.mass");
  const config = JSON.parse(
    await page.getByLabel("Robot configuration").textContent()
  );
  expect(config.mass).toEqual({ exp: "robot.mass", val: 50 });
});

test("editing a module preserves the other module expressions", async ({
  page
}) => {
  const expression = "Translation2d(1 m, 2 m)";
  await page.getByLabel("Swerve module 1 position").fill(expression);
  const config = JSON.parse(
    await page.getByLabel("Robot configuration").textContent()
  );
  expect(config.wheels.swerve.modules[0].exp).toBe(expression);
  expect(config.wheels.swerve.modules[1].exp).toBe("Translation2d(0 m, 0 m)");
});
