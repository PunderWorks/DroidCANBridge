"""Tests for merge_image.py: python3 -m unittest discover -s scripts/firmware -p 'test_*.py'"""

import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import merge_image as mi  # noqa: E402


def image(base, size, stamp=True):
    img = bytearray((i * 7 + 3) & 0xFF for i in range(size))
    struct.pack_into("<II", img, 0, 0x20007700, base + 0xC1)
    desc = bytearray(80)
    desc[0:8] = mi.DESCRIPTOR_MAGIC
    if stamp:
        desc[28:32] = mi.STAMP
    img[mi.DESCRIPTOR_OFFSET:mi.DESCRIPTOR_OFFSET + 80] = desc
    return bytes(img)


class MergeTest(unittest.TestCase):
    def test_layout(self):
        boot = image(0x08000000, 1000, stamp=False)
        app = image(0x08008000, 3000)
        full = mi.merge(boot, app)
        self.assertEqual(len(full), 0x8000 + 3000)
        self.assertEqual(full[:1000], boot)
        self.assertEqual(set(full[1000:0x8000]), {0xFF})
        self.assertEqual(full[0x8000:], app)

    def test_sizes(self):
        app = image(0x08008000, 3000)
        with self.assertRaisesRegex(mi.MergeError, "bootloader is 32769"):
            mi.merge(image(0x08000000, 0x8001), app)
        with self.assertRaisesRegex(mi.MergeError, "application is"):
            mi.merge(image(0x08000000, 1000), image(0x08008000, mi.APP_SIZE + 8))
        mi.merge(image(0x08000000, 0x8000), app)

    def test_vector_tables(self):
        boot = image(0x08000000, 1000)
        with self.assertRaisesRegex(mi.MergeError, "application: reset vector"):
            mi.merge(boot, image(0x08000000, 3000))  # linked at the wrong address
        bad_sp = bytearray(boot)
        struct.pack_into("<I", bad_sp, 0, 0x08000000)
        with self.assertRaisesRegex(mi.MergeError, "bootloader: stack pointer"):
            mi.merge(bytes(bad_sp), image(0x08008000, 3000))
        with self.assertRaisesRegex(mi.MergeError, "too short"):
            mi.merge(b"\0" * 4, image(0x08008000, 3000))

    def test_application_must_be_stamped(self):
        with self.assertRaisesRegex(mi.MergeError, "isn't stamped"):
            mi.merge(image(0x08000000, 1000), image(0x08008000, 3000, stamp=False))

    def test_descriptor_must_follow_the_vector_table(self):
        app = bytearray(image(0x08008000, 3000))
        app[0x200:0x250] = app[mi.DESCRIPTOR_OFFSET:mi.DESCRIPTOR_OFFSET + 80]
        app[mi.DESCRIPTOR_OFFSET:mi.DESCRIPTOR_OFFSET + 80] = bytes(80)
        with self.assertRaisesRegex(mi.MergeError, "no app descriptor at 0xc0"):
            mi.merge(image(0x08000000, 1000), bytes(app))

    def test_main(self):
        tmp = Path(tempfile.mkdtemp())
        (tmp / "b.bin").write_bytes(image(0x08000000, 1000))
        (tmp / "a.bin").write_bytes(image(0x08008000, 3000))
        self.assertEqual(mi.main([str(tmp / "b.bin"), str(tmp / "a.bin"), "-o", str(tmp / "f.bin")]), 0)
        self.assertEqual(len((tmp / "f.bin").read_bytes()), 0x8000 + 3000)
        (tmp / "a.bin").write_bytes(image(0x08008000, 3000, stamp=False))
        self.assertEqual(mi.main([str(tmp / "b.bin"), str(tmp / "a.bin"), "-o", str(tmp / "g.bin")]), 1)
        self.assertFalse((tmp / "g.bin").exists())


if __name__ == "__main__":
    unittest.main()
