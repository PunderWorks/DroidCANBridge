#!/usr/bin/env python3
"""Merges the CAN bootloader and the application into one image from
0x08000000, for the web installer and STM32CubeProgrammer: the bootloader,
0xFF up to 0x08008000, then the application (src/core/memory_map.h).

The application must be stamped (scripts/firmware/stamp_app.py runs after
every build; the bootloader runs nothing else) and carry its app descriptor
right after the vector table, where the installer reads the version. Amidala's CAN update takes
the application image alone, never this one.

Usage: scripts/firmware/merge_image.py BOOTLOADER.bin APP.bin -o FULL.bin
"""

import argparse
import struct
import sys

BOOTLOADER_SIZE = 0x8000
APP_SIZE = 0x0803F800 - 0x08008000
RAM = (0x20000000, 0x20000000 + 30 * 1024)
STAMP = struct.pack("<I", 0x53544D50)  # "STMP", reserved[2] of a stamped descriptor
DESCRIPTOR_MAGIC = b"PWAppDsc"
DESCRIPTOR_OFFSET = 0xC0  # right after the vector table (src/core/memory_map.h, kAppDescriptorOffset)


class MergeError(Exception):
    pass


def check_vectors(image, base, what):
    if len(image) < 8:
        raise MergeError(f"{what} is too short for a vector table")
    sp, reset = struct.unpack_from("<II", image)
    if not RAM[0] < sp <= RAM[1]:
        raise MergeError(f"{what}: stack pointer 0x{sp:08x} isn't in RAM")
    if not (reset & 1) or not base <= reset & ~1 < base + len(image):
        raise MergeError(f"{what}: reset vector 0x{reset:08x} isn't inside the image at 0x{base:08x}")


def stamped(app):
    at = DESCRIPTOR_OFFSET
    return app[at + 20 + 8:at + 20 + 12] == STAMP


def merge(bootloader, app):
    if len(bootloader) > BOOTLOADER_SIZE:
        raise MergeError(f"bootloader is {len(bootloader)} bytes; at most {BOOTLOADER_SIZE} fit")
    if len(app) > APP_SIZE:
        raise MergeError(f"application is {len(app)} bytes; at most {APP_SIZE} fit")
    check_vectors(bootloader, 0x08000000, "bootloader")
    check_vectors(app, 0x08008000, "application")
    if app[DESCRIPTOR_OFFSET:DESCRIPTOR_OFFSET + 8] != DESCRIPTOR_MAGIC:
        raise MergeError(f"application has no app descriptor at 0x{DESCRIPTOR_OFFSET:x}, where the installer reads it")
    if not stamped(app):
        raise MergeError("application isn't stamped (scripts/firmware/stamp_app.py)")
    return bytes(bootloader) + b"\xff" * (BOOTLOADER_SIZE - len(bootloader)) + bytes(app)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("bootloader")
    ap.add_argument("app")
    ap.add_argument("-o", "--out", required=True)
    args = ap.parse_args(argv)
    try:
        with open(args.bootloader, "rb") as f:
            boot = f.read()
        with open(args.app, "rb") as f:
            app = f.read()
        full = merge(boot, app)
    except MergeError as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    with open(args.out, "wb") as f:
        f.write(full)
    print(f"{args.out}: bootloader {len(boot)} B + application {len(app)} B = {len(full)} B")
    return 0


if __name__ == "__main__":
    sys.exit(main())
