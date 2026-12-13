#!/usr/bin/env python3
# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Exercise ELF and SBOM gate failures on temporary Linux fixtures."""

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

SCRIPTS = Path(__file__).resolve().parent
SOURCE = """#include <cstdio>
int main(int argc, char** argv) {
    char buffer[32];
    return std::snprintf(buffer, static_cast<unsigned>(argc), "%s", argv[0]) < 0;
}
"""


class HardeningGates(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.temp = Path(temp.name)
        (self.temp / "CMakeCache.txt").write_text(
            f"CMAKE_COMMAND:INTERNAL={shutil.which('cmake')}\n"
            f"CMAKE_CXX_COMPILER:FILEPATH={shutil.which('c++')}\n",
            encoding="utf-8",
        )

    def expect_exit(self, expected, script, *args):
        result = subprocess.run(
            [sys.executable, SCRIPTS / script, *args], capture_output=True, text=True,
        )
        self.assertEqual(result.returncode, expected, result.stdout + result.stderr)
        return result

    def test_strict_fortify_rejects_unfortified_fixture(self):
        for build, fortify_flag in (("fortified", "-D_FORTIFY_SOURCE=2"),
                                    ("unfortified", "-U_FORTIFY_SOURCE")):
            binary = self.temp / build / "fixture"
            binary.parent.mkdir()
            subprocess.run(
                [os.environ.get("CXX", "c++"), "-std=c++17", "-O2", "-fstack-protector-strong",
                 "-fPIE", "-Wformat=2", "-Wformat-security", "-pie", "-Wl,-z,relro,-z,now",
                 "-Wl,-z,noexecstack", fortify_flag, "-x", "c++", "-", "-o", binary],
                input=SOURCE, text=True, check=True,
            )
        good = self.temp / "fortified" / "fixture"
        bad = self.temp / "unfortified" / "fixture"
        script = "check-binary-hardening.py"
        args = ("--strict", "--require-fortify", "fixture")
        self.expect_exit(0, script, *args, good)
        self.expect_exit(0, script, "--strict", bad)
        failed = self.expect_exit(1, script, *args, bad)
        self.assertIn("missing Fortify symbols", failed.stderr)
        excepted = self.expect_exit(0, script, *args, "--fortify-exception", "fixture:test waiver", bad)
        self.assertIn("exception: test waiver", excepted.stdout)
        self.expect_exit(2, script, *args, "--fortify-exception", "fixture:", bad)

    def test_artifact_verification_rejects_missing_and_tampered_files(self):
        script = "generate-sbom.py"
        sbom = self.temp / "release.cdx.json"
        artifact = self.temp / "daemon"
        artifact.write_bytes(b"exact build")
        self.expect_exit(0, script, "--build-dir", self.temp, "--output", sbom, "--artifact", artifact)
        self.expect_exit(0, script, "--verify", sbom)
        artifact.unlink()
        missing = self.expect_exit(1, script, "--verify", sbom)
        self.assertIn("No such file or directory", missing.stderr)
        artifact.write_bytes(b"other build")
        tampered = self.expect_exit(1, script, "--verify", sbom)
        self.assertIn("SHA-256 or size mismatch", tampered.stderr)
        self.expect_exit(0, script, "--build-dir", self.temp, "--output", sbom)
        empty = self.expect_exit(1, script, "--verify", sbom)
        self.assertIn("SBOM contains no built artifacts", empty.stderr)

    def test_artifact_verification_requires_each_expected_path(self):
        script = "generate-sbom.py"
        sbom = self.temp / "release.cdx.json"
        first = self.temp / "daemon"
        second = self.temp / "alternate" / "daemon"
        second.parent.mkdir()
        first.write_bytes(b"first build")
        second.write_bytes(b"second build")
        output = ("--build-dir", self.temp, "--output", sbom)
        artifacts = ("--artifact", first, "--artifact", second)
        self.expect_exit(0, script, *output, "--artifact", first)
        missing = self.expect_exit(1, script, "--verify", sbom, *artifacts)
        self.assertIn("missing required artifact(s) from SBOM: alternate/daemon", missing.stderr)
        self.expect_exit(0, script, *output, *artifacts)
        self.expect_exit(0, script, "--verify", sbom, *artifacts)


if __name__ == "__main__":
    unittest.main(verbosity=2)
