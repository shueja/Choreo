import ctypes
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock


if os.name == "nt":
    ctypes.windll.kernel32.SetErrorMode(0x8007)

FIXTURE = Path(sys.argv.pop(1)).resolve()
SECOND_UUID = "00000000-0000-4000-8000-000000002007"
GENERATOR = os.environ.get("CHOREO_GENERATOR_TEST_EXECUTABLE")
if not GENERATOR:
    print("Real generator path not configured")
    sys.exit(77)
GENERATOR = Path(GENERATOR).resolve()


class ProjectGenerationTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="choreo-cli-test-")
        self.addCleanup(self.temporary.cleanup)
        self.directory = Path(self.temporary.name)
        fixture = subprocess.run(
            [str(FIXTURE), "--write-cli-fixture", str(self.directory)],
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=30,
        )
        self.assertEqual(fixture.returncode, 0, fixture.stdout + fixture.stderr)
        self.project = self.directory / "Fixture.chor"
        self.first = self.directory / "First.traj"
        self.second = self.directory / f"{SECOND_UUID}.traj"
        self.java = self.directory / "src" / "main" / "java" / "example"

    def run_generator(self, *arguments):
        return subprocess.run(
            [str(GENERATOR), "--chor", str(self.project), "--generate", *arguments],
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=120,
        )

    def assert_success(self, result):
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_selected_trajectory_is_evaluated_saved_and_codegen_refreshed(self):
        original_project = self.project.read_bytes()
        original_second = self.second.read_bytes()
        result = self.run_generator("--trajectory", "First")
        self.assert_success(result)
        trajectory = json.loads(self.first.read_text(encoding="utf-8"))
        self.assertEqual(trajectory["params"]["waypoints"][0]["pose"]["exp"],
                         "Pose2d(length, 0 m, 0 rad)")
        self.assertEqual(
            trajectory["params"]["waypoints"][0]["pose"]["val"]["translation"]["x"],
            2,
        )
        self.assertTrue(trajectory["output"]["trajectory"]["samples"])
        self.assertEqual(self.second.read_bytes(), original_second)
        self.assertEqual(self.project.read_bytes(), original_project)
        self.assertIn("First", (self.java / "ChoreoTraj.java").read_text())
        self.assertIn("length", (self.java / "ChoreoVars.java").read_text())

    def test_all_trajectories_are_generated_and_included_in_java(self):
        result = self.run_generator("--all-trajectory")
        self.assert_success(result)
        for path in (self.first, self.second):
            trajectory = json.loads(path.read_text(encoding="utf-8"))
            self.assertTrue(trajectory["output"]["trajectory"]["samples"])
        java = (self.java / "ChoreoTraj.java").read_text()
        self.assertIn("First", java)
        self.assertIn("Second", java)

    def test_unknown_selection_does_not_modify_trajectories(self):
        original = self.first.read_bytes()
        result = self.run_generator("--trajectory", "First,Missing")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Trajectory not found", result.stderr)
        self.assertEqual(self.first.read_bytes(), original)
        self.assertFalse((self.java / "ChoreoTraj.java").exists())

    def test_repeated_names_select_multiple_trajectories(self):
        result = self.run_generator("--trajectory", "First", "--trajectory", "Second")
        self.assert_success(result)
        for path in (self.first, self.second):
            trajectory = json.loads(path.read_text(encoding="utf-8"))
            self.assertTrue(trajectory["output"]["trajectory"]["samples"])

    def test_comma_separated_names_select_multiple_trajectories(self):
        result = self.run_generator("--trajectory", "First,Second")
        self.assert_success(result)
        for path in (self.first, self.second):
            trajectory = json.loads(path.read_text(encoding="utf-8"))
            self.assertTrue(trajectory["output"]["trajectory"]["samples"])

    def test_each_trajectory_runs_in_its_own_subprocess(self):
        process = subprocess.Popen(
            [str(GENERATOR), "--chor", str(self.project), "--generate",
             "--all-trajectory"],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            encoding="utf-8",
            errors="replace",
        )
        try:
            stdout, stderr = process.communicate(timeout=120)
        except subprocess.TimeoutExpired:
            process.kill()
            process.communicate()
            raise
        self.assertEqual(process.returncode, 0, stdout + stderr)
        worker_ids = re.findall(r"worker PID (\d+)", stdout)
        self.assertEqual(len(worker_ids), 2, stdout)
        self.assertEqual(len(set(worker_ids)), 2, stdout)
        self.assertNotIn(str(process.pid), worker_ids, stdout)

    def test_generator_invoked_from_path_finds_its_workers(self):
        path = str(GENERATOR.parent) + os.pathsep + os.environ["PATH"]
        with mock.patch.dict(os.environ, {"PATH": path}):
            result = subprocess.run(
                [GENERATOR.name, "--chor", str(self.project), "--generate",
                 "--trajectory", "First"],
                cwd=self.directory,
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
                timeout=120,
            )
        self.assert_success(result)

    def test_project_path_with_unicode_is_supported(self):
        destination = self.directory / "trajets-\u8def"
        destination.mkdir()
        for path in (self.project, self.first, self.second, self.directory / "src"):
            shutil.move(str(path), str(destination / path.name))
        project = destination / "projet-\u8def.chor"
        (destination / self.project.name).rename(project)
        self.project = project
        self.first = destination / self.first.name
        result = self.run_generator("--trajectory", "First")
        self.assert_success(result)
        trajectory = json.loads(self.first.read_text(encoding="utf-8"))
        self.assertTrue(trajectory["output"]["trajectory"]["samples"])

    def test_ambiguous_names_are_rejected(self):
        trajectory = json.loads(self.second.read_text(encoding="utf-8"))
        trajectory["name"] = "First"
        self.second.write_text(json.dumps(trajectory), encoding="utf-8")
        result = self.run_generator("--trajectory", "First")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Ambiguous trajectory name", result.stderr)

    def test_failed_generation_does_not_write_any_selected_trajectory(self):
        trajectory = json.loads(self.second.read_text(encoding="utf-8"))
        trajectory["params"]["waypoints"].pop()
        self.second.write_text(json.dumps(trajectory), encoding="utf-8")
        original_first = self.first.read_bytes()
        original_second = self.second.read_bytes()
        result = self.run_generator("--all-trajectory")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("at least 2", result.stderr)
        self.assertEqual(self.first.read_bytes(), original_first)
        self.assertEqual(self.second.read_bytes(), original_second)

    def test_invalid_expression_does_not_modify_trajectories(self):
        project = json.loads(self.project.read_text(encoding="utf-8"))
        variable = next(iter(project["variables"]["variables"].values()))
        variable["expression"] = "invalid_expression"
        self.project.write_text(json.dumps(project), encoding="utf-8")
        original = self.first.read_bytes()
        result = self.run_generator("--all-trajectory")
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(self.first.read_bytes(), original)
        self.assertFalse((self.java / "ChoreoTraj.java").exists())

    def test_conflicting_selection_options_are_rejected(self):
        result = self.run_generator("--all-trajectory", "--trajectory", "First")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("either --all-trajectory", result.stderr)

    def test_non_generated_java_is_not_overwritten(self):
        path = self.java / "ChoreoTraj.java"
        path.write_text("user-owned file", encoding="utf-8")
        result = self.run_generator("--trajectory", "First")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Refusing to overwrite", result.stderr)
        self.assertEqual(path.read_text(encoding="utf-8"), "user-owned file")


if __name__ == "__main__":
    unittest.main()
