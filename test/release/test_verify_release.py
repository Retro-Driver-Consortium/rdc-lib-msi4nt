# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

"""Exercise the release verifier against rebuilt and tampered packages."""

import os
from pathlib import Path
import runpy
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
from zipfile import ZipFile


VERIFIER = Path(__file__).with_name("verify-release.py").resolve()
ROOT = VERIFIER.parents[2]


class ReleaseChecks(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        verifier = runpy.run_path(str(VERIFIER))
        _, released, tree, _ = verifier["verify_tree"]()
        cls.archive = verifier["build_zip"](tree, released)
        cls.archive_name = verifier["ARCHIVE"]
        cls.checksum = Path(verifier["ARCHIVE_CHECKSUM"])
        cls.release = Path(verifier["RELEASE"])

    def check_verifier(self, *args, error=None, env=None, script=VERIFIER):
        command = [sys.executable, str(script), *(str(arg) for arg in args)]
        result = subprocess.run(command, env=env,
                                capture_output=True, text=True)
        output = result.stdout + result.stderr
        if error is None:
            self.assertEqual(result.returncode, 0, output)
        else:
            self.assertEqual(result.returncode, 1, output)
            self.assertIn(error, result.stderr)

    def test_rebuild_across_timezones(self):
        for zone in ("UTC", "EST5", None):
            with self.subTest(TZ=zone):
                env = os.environ.copy()
                if zone is None:
                    env.pop("TZ", None)
                else:
                    env["TZ"] = zone
                self.check_verifier("--rebuild", env=env)

    def test_tag_timestamp_offsets(self):
        verifier = runpy.run_path(str(VERIFIER))
        verify_tree = verifier["verify_tree"]
        build_zip = verifier["build_zip"]
        git = verifier["git"]
        # The date of the readme.txt, which is the tag's own
        day = verify_tree()[1].date().isoformat().encode("ascii")

        def tag_date(timestamp):
            def git_with_tag_date(*args, **kwargs):
                if args[0] == "for-each-ref":
                    return timestamp + b"\n"
                return git(*args, **kwargs)

            return patch.dict(verify_tree.__globals__, git=git_with_tag_date)

        with tag_date(day + b"T22:30:00+00:00"):
            _, released, tree, _ = verify_tree()
            utc_archive = build_zip(tree, released)
        with tag_date(day + b"T22:30:00Z"):
            _, released, tree, _ = verify_tree()
            self.assertEqual(build_zip(tree, released), utc_archive)
        with tag_date(day + b"T22:30:00"):
            _, released, tree, _ = verify_tree()
            with self.assertRaisesRegex(ValueError, "timestamp must include a UTC offset"):
                build_zip(tree, released)

    def test_trailing_bytes(self):
        with TemporaryDirectory() as temp:
            archive = Path(temp) / "trailing.zip"
            archive.write_bytes(self.archive + b"trailing bytes")
            self.check_verifier(archive, error="ZIP SHA-256 differs")

    def test_extra_entry(self):
        with TemporaryDirectory() as temp:
            archive = Path(temp) / "extra.zip"
            archive.write_bytes(self.archive)
            with ZipFile(archive, "a") as zip_file:
                zip_file.writestr(f"{Path(self.archive_name).stem}/extra.txt", "extra entry")
            self.check_verifier(archive, error="ZIP inventory differs")

    def test_wrong_checksum(self):
        # Use the real tag with an isolated working copy of the package.
        git_dir = subprocess.check_output(
            ["git", "rev-parse", "--absolute-git-dir"], cwd=ROOT, text=True).strip()
        with TemporaryDirectory() as temp:
            root = Path(temp)
            script = root / VERIFIER.relative_to(ROOT)
            script.parent.mkdir(parents=True)
            shutil.copyfile(VERIFIER, script)
            shutil.copytree(ROOT / self.release, root / self.release)
            (root / self.checksum).write_bytes(f"{'0' * 64} *{self.archive_name}\n".encode("ascii"))
            env = dict(os.environ, GIT_DIR=git_dir, GIT_WORK_TREE=temp)
            self.check_verifier(error=f"{self.checksum.as_posix()} differs from its tagged blob",
                                env=env, script=script)


if __name__ == "__main__":
    unittest.main()
