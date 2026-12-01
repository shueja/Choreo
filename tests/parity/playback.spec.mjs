import { expect, test } from "@playwright/test";

test.beforeEach(async ({ page }) => {
  await page.goto("/tests/parity/playback.html");
});

test("Space starts and pauses path playback", async ({ page }) => {
  await page.keyboard.press("Space");
  await expect(
    page.getByRole("button", { name: "Pause path animation" })
  ).toBeVisible();
  await page.keyboard.press("Space");
  await expect(
    page.getByRole("button", { name: "Play path animation" })
  ).toBeVisible();
});

test("repeated Space keydown does not toggle playback again", async ({
  page
}) => {
  await page.keyboard.down("Space");
  await expect(
    page.getByRole("button", { name: "Pause path animation" })
  ).toBeVisible();
  await page.keyboard.down("Space");
  await expect(
    page.getByRole("button", { name: "Pause path animation" })
  ).toBeVisible();
  await page.keyboard.up("Space");
});

test("Space remains available while editing an expression", async ({
  page
}) => {
  const input = page.getByLabel("Expression");
  await input.focus();
  await page.keyboard.press("Space");
  await expect(input).toHaveValue(" ");
  await expect(
    page.getByRole("button", { name: "Play path animation" })
  ).toBeVisible();
});

test("Space activates a focused playback button only once", async ({
  page
}) => {
  await page.getByRole("button", { name: "Play path animation" }).focus();
  await page.keyboard.press("Space");
  await expect(
    page.getByRole("button", { name: "Pause path animation" })
  ).toBeVisible();
});

test("Space on the playback slider does not start playback", async ({
  page
}) => {
  await page.getByRole("slider", { name: "Path animation time" }).focus();
  await page.keyboard.press("Space");
  await expect(
    page.getByRole("button", { name: "Play path animation" })
  ).toBeVisible();
});

test("starting playback at the end restarts the path", async ({ page }) => {
  const slider = page.getByRole("slider", { name: "Path animation time" });
  await slider.focus();
  await page.keyboard.press("End");
  await expect(slider).toHaveAttribute("aria-valuenow", "10");
  await page.getByRole("button", { name: "Play path animation" }).click();
  await expect(
    page.getByRole("button", { name: "Pause path animation" })
  ).toBeVisible();
  await expect(slider).not.toHaveAttribute("aria-valuenow", "10");
});
