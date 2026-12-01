const fs = require("node:fs");
const path = require("node:path");

const triple = process.env.TAURI_ENV_TARGET_TRIPLE;
const extension = process.env.TAURI_ENV_FAMILY === "windows" ? ".exe" : "";
const nativeSources = [
  ["choreo_server", "CHOREO_SERVER_BIN"],
  ["generator", "CHOREO_GENERATOR_BIN"]
];

if (!triple) {
  throw new Error("TAURI_ENV_TARGET_TRIPLE must be set by Tauri");
}

for (const [name, variable] of nativeSources) {
  const source = process.env[variable];
  if (!source || !fs.statSync(source, { throwIfNoEntry: false })?.isFile()) {
    throw new Error(`${variable} must point to a built native executable`);
  }
  const destination = path.join("target", `${name}-${triple}${extension}`);
  fs.copyFileSync(source, destination);
  const standaloneDirectory = path.join("target", triple, "release");
  fs.mkdirSync(standaloneDirectory, { recursive: true });
  fs.copyFileSync(
    source,
    path.join(standaloneDirectory, `${name}${extension}`)
  );
  console.log(`Copied ${source} to ${destination}`);
}

const runtimeDirectory = path.join("target", "choreo-runtime");
fs.mkdirSync(runtimeDirectory, { recursive: true });
const sourceDirectory = process.env.CHOREO_NATIVE_LIBRARY_DIR;
if (process.env.TAURI_ENV_FAMILY === "windows" && !sourceDirectory) {
  throw new Error(
    "CHOREO_NATIVE_LIBRARY_DIR must contain the native runtime DLLs"
  );
}
const libraries = sourceDirectory
  ? fs
      .readdirSync(sourceDirectory)
      .filter((name) => /\.(dll|dylib|so(?:\.\d+)*)$/i.test(name))
  : [];
for (const existing of fs.readdirSync(runtimeDirectory)) {
  if (!libraries.includes(existing)) {
    throw new Error(
      `Unexpected file in ${runtimeDirectory}: ${existing}; remove stale bundle files before continuing`
    );
  }
}
for (const library of libraries) {
  fs.copyFileSync(
    path.join(sourceDirectory, library),
    path.join(runtimeDirectory, library)
  );
}
