#!/usr/bin/env python3
"""Packages a firmware build for the web installer (installer/).

Writes <out>/manifest.json and <out>/<version>/firmware.bin. The page reads
the manifest, downloads the image beside it, and checks its size and SHA-256
before writing it to a bridge. With --none it writes a manifest with no
firmware, and the page says nothing has been released yet.

The release tag must be v<version>, where <version> is FIRMWARE_MAJOR.MINOR.
PATCH in src/version.h, so the page never shows a version the image doesn't
carry.
"""

import argparse
import hashlib
import json
import re
import shutil
import sys
from pathlib import Path

# The linker script's flash length: everything below the settings page.
MAX_IMAGE_SIZE = 0x0803F800 - 0x08000000


def firmware_version(version_header: str) -> str:
    parts = []
    for name in ("MAJOR", "MINOR", "PATCH"):
        m = re.search(rf"^#define\s+FIRMWARE_{name}\s+(\d+)\b", version_header, re.M)
        if not m:
            raise ValueError(f"FIRMWARE_{name} not found in version.h")
        parts.append(m.group(1))
    return ".".join(parts)


def build_manifest(image: bytes, version: str, tag: str, release_url: str) -> dict:
    if tag != f"v{version}":
        raise ValueError(f"release tag {tag} doesn't match firmware version {version} (expected v{version})")
    if not image:
        raise ValueError("firmware image is empty")
    if len(image) > MAX_IMAGE_SIZE:
        raise ValueError(f"firmware image is {len(image)} bytes; at most {MAX_IMAGE_SIZE} fit")
    return {
        "version": version,
        "tag": tag,
        "release_url": release_url,
        "file": f"{version}/firmware.bin",
        "size": len(image),
        "sha256": hashlib.sha256(image).hexdigest(),
    }


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", required=True, type=Path, help="site folder for manifest.json and the image")
    ap.add_argument("--none", action="store_true", help="no release yet: write an empty manifest")
    ap.add_argument("--bin", type=Path, help="firmware.bin from `pio run -e droidcanbridge`")
    ap.add_argument("--version-header", type=Path, help="the release's src/version.h")
    ap.add_argument("--tag", help="the release tag, v<version>")
    ap.add_argument("--release-url", default="", help="the release's page")
    args = ap.parse_args(argv)

    args.out.mkdir(parents=True, exist_ok=True)
    if args.none:
        manifest = {"version": None}
    else:
        if not (args.bin and args.version_header and args.tag):
            ap.error("--bin, --version-header and --tag are required without --none")
        image = args.bin.read_bytes()
        version = firmware_version(args.version_header.read_text())
        try:
            manifest = build_manifest(image, version, args.tag, args.release_url)
        except ValueError as e:
            print(f"error: {e}", file=sys.stderr)
            return 1
        (args.out / version).mkdir(exist_ok=True)
        shutil.copyfile(args.bin, args.out / manifest["file"])
    (args.out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(json.dumps(manifest))
    return 0


if __name__ == "__main__":
    sys.exit(main())
