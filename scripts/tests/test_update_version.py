import json
import shutil
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import tomlkit

import update_version


class UpdateVersionTest(unittest.TestCase):
    def setUp(self):
        self.temp_dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp_dir.cleanup)
        self.root = Path(self.temp_dir.name)
        repo_root = Path(__file__).resolve().parents[2]
        for location in update_version.LOCATIONS:
            destination = self.root / location.relative_path
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(repo_root / location.relative_path, destination)
        self.module_path = patch.object(
            update_version, "__file__", str(self.root / "update_version.py")
        )
        self.module_path.start()
        self.addCleanup(self.module_path.stop)
        self.which = patch.object(
            update_version.shutil, "which", return_value="pnpm-test"
        )
        self.pnpm = self.which.start()
        self.addCleanup(self.which.stop)
        self.prettier = patch.object(update_version.subprocess, "check_call")
        self.prettier_call = self.prettier.start()
        self.addCleanup(self.prettier.stop)

    def assert_release_versions(self, version, cargo_version):
        with (self.root / "package.json").open() as file:
            self.assertEqual(json.load(file)["version"], version)
        for name in ("ChoreoLib2026.json", "ChoreoLib2027Alpha.json"):
            with (self.root / "choreolib" / "vendor_jsons" / name).open() as file:
                vendor = json.load(file)
            self.assertEqual(vendor["version"], version, name)
            self.assertEqual(
                vendor["javaDependencies"][0]["version"], version, name
            )
            self.assertEqual(
                vendor["cppDependencies"][0]["version"], version, name
            )
        with (self.root / "src-tauri" / "tauri.conf.json").open() as file:
            tauri = json.load(file)
        self.assertEqual(tauri["version"], version)
        self.assertEqual(tauri["app"]["windows"][0]["title"], f"Choreo v{version}")
        with (self.root / "src-tauri" / "Cargo.toml").open() as file:
            cargo = tomlkit.load(file)
        self.assertEqual(cargo["package"]["version"], cargo_version)
        self.prettier_call.assert_called_once_with(
            ["pnpm-test", "prettier", "--write", "."]
        )

    def test_release_updates_all_packaged_version_targets(self):
        update_version.update_version("v2026.1.2")
        self.assert_release_versions("2026.1.2", "2026.1.2")

    def test_prerelease_uses_cargo_compatible_version(self):
        update_version.update_version("v2026.1.2-beta-3")
        self.assert_release_versions("2026.1.2-beta-3", "2026.1.2-beta.3")

    def test_missing_pnpm_does_not_modify_version_files(self):
        self.pnpm.return_value = None
        package = self.root / "package.json"
        original = package.read_bytes()
        with self.assertRaisesRegex(FileNotFoundError, "pnpm is required"):
            update_version.update_version("v2026.1.2")
        self.assertEqual(package.read_bytes(), original)
        self.prettier_call.assert_not_called()
