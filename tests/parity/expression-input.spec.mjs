import { expect, test } from "@playwright/test";

test.beforeEach(async ({ page }) => {
  await page.goto("/tests/parity/expression-input.html", {
    waitUntil: "domcontentloaded"
  });
});

test("Escape restores the expression without committing the draft", async ({
  page
}) => {
  const input = page.getByRole("textbox", { name: "Length" });
  await input.fill("3 m");
  await input.press("Escape");
  await expect(input).toHaveValue("2 m");
  await expect(page.getByLabel("Commit count")).toHaveText("0");
});

test("Enter commits a nonempty expression", async ({ page }) => {
  const input = page.getByRole("textbox", { name: "Length" });
  await input.fill("3 m");
  await input.press("Enter");
  await expect(input).toHaveValue("3 m");
  await expect(page.getByLabel("Commit count")).toHaveText("1");
});

test("an empty expression is not committed", async ({ page }) => {
  const input = page.getByRole("textbox", { name: "Length" });
  await input.fill(" ");
  await input.press("Enter");
  await expect(page.getByLabel("Commit count")).toHaveText("0");
});

test("a rejected expression remains editable and is marked invalid", async ({
  page
}) => {
  const input = page.getByRole("textbox", { name: "Length" });
  await input.fill("invalid");
  await input.press("Enter");
  await expect(input).toHaveValue("invalid");
  await expect(input).toHaveAttribute("aria-invalid", "true");
  await expect(page.getByLabel("Commit count")).toHaveText("0");
  await input.press("Escape");
  await expect(input).toHaveValue("2 m");
});
