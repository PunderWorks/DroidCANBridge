"""Tests for installer_manifest.py: python3 -m unittest discover -s scripts -p 'test_installer_manifest.py'"""

import hashlib
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import installer_manifest as im  # noqa: E402

HEADER = """#pragma once
#define FIRMWARE_MAJOR 1
#define FIRMWARE_MINOR 12
#define FIRMWARE_PATCH 3
#define HW_MAJOR 1
"""


class VersionTest(unittest.TestCase):
    def test_reads_the_version(self):
        self.assertEqual(im.firmware_version(HEADER), "1.12.3")

    def test_the_repo_header_has_a_version(self):
        header = Path(__file__).resolve().parent.parent / "src" / "version.h"
        self.assertRegex(im.firmware_version(header.read_text()), r"^\d+\.\d+\.\d+$")

    def test_missing_part(self):
        with self.assertRaisesRegex(ValueError, "FIRMWARE_PATCH"):
            im.firmware_version(HEADER.replace("FIRMWARE_PATCH", "X"))


class ManifestTest(unittest.TestCase):
    def test_manifest(self):
        m = im.build_manifest(b"\x01\x02\x03", "1.12.3", "v1.12.3", "https://example.invalid/r", b"\x03")
        self.assertEqual(m, {
            "version": "1.12.3", "tag": "v1.12.3", "release_url": "https://example.invalid/r",
            "file": "1.12.3/firmware.bin", "size": 3, "sha256": hashlib.sha256(b"\x01\x02\x03").hexdigest(),
            "app": {"file": "1.12.3/app.bin", "size": 1, "sha256": hashlib.sha256(b"\x03").hexdigest()},
        })

    def test_before_the_bootloader_there_is_no_application_image(self):
        self.assertNotIn("app", im.build_manifest(b"abc", "0.1.0", "v0.1.0", ""))

    def test_needs_an_application_inside_the_image(self):
        with self.assertRaisesRegex(ValueError, "application image is empty"):
            im.build_manifest(b"abc", "1.0.0", "v1.0.0", "", b"")
        with self.assertRaisesRegex(ValueError, "part of the merged image"):
            im.build_manifest(b"abc", "1.0.0", "v1.0.0", "", b"abc")

    def test_tag_must_match(self):
        with self.assertRaisesRegex(ValueError, "expected v1.12.3"):
            im.build_manifest(b"xy", "1.12.3", "v1.12.4", "", b"y")

    def test_size_limits(self):
        with self.assertRaisesRegex(ValueError, "empty"):
            im.build_manifest(b"", "1.0.0", "v1.0.0", "", b"y")
        with self.assertRaisesRegex(ValueError, "at most 260096"):
            im.build_manifest(b"\0" * 260097, "1.0.0", "v1.0.0", "", b"y")
        im.build_manifest(b"\0" * 260096, "1.0.0", "v1.0.0", "", b"y")


class MainTest(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        (self.tmp / "version.h").write_text(HEADER)
        (self.tmp / "firmware.bin").write_bytes(b"image")
        (self.tmp / "app.bin").write_bytes(b"ge")

    def run_main(self, *args):
        return im.main([str(a) for a in args])

    def test_writes_manifest_and_image(self):
        out = self.tmp / "site"
        rc = self.run_main("--out", out, "--bin", self.tmp / "firmware.bin", "--app-bin", self.tmp / "app.bin",
                           "--version-header", self.tmp / "version.h", "--tag", "v1.12.3")
        self.assertEqual(rc, 0)
        m = json.loads((out / "manifest.json").read_text())
        self.assertEqual(m["size"], 5)
        self.assertEqual((out / m["file"]).read_bytes(), b"image")
        self.assertEqual((out / m["app"]["file"]).read_bytes(), b"ge")

    def test_none(self):
        out = self.tmp / "site"
        self.assertEqual(self.run_main("--out", out, "--none"), 0)
        self.assertEqual(json.loads((out / "manifest.json").read_text()), {"version": None})

    def test_bad_tag_fails_and_writes_nothing(self):
        out = self.tmp / "site"
        rc = self.run_main("--out", out, "--bin", self.tmp / "firmware.bin", "--app-bin", self.tmp / "app.bin",
                           "--version-header", self.tmp / "version.h", "--tag", "v9.9.9")
        self.assertEqual(rc, 1)
        self.assertFalse((out / "manifest.json").exists())

    def test_needs_inputs(self):
        with self.assertRaises(SystemExit):
            self.run_main("--out", self.tmp / "site", "--tag", "v1.12.3")


if __name__ == "__main__":
    unittest.main()
