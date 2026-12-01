import { defineConfig } from "@playwright/test";
import { fileURLToPath } from "node:url";

export default defineConfig({
  testDir: ".",
  testMatch: "*.spec.mjs",
  use: {
    baseURL: "http://127.0.0.1:4179",
    browserName: "chromium"
  },
  webServer: {
    command: `pnpm exec vite --host 127.0.0.1 --port 4179 --strictPort --config "${fileURLToPath(new URL("./vite.config.mjs", import.meta.url))}"`,
    cwd: fileURLToPath(new URL("../..", import.meta.url)),
    url: "http://127.0.0.1:4179",
    reuseExistingServer: false
  }
});
