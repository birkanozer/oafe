"""Tests for tools/motus_image.py: the image CRC rule shared with firmware/common/oac_loader (OacImage.cpp), the
post-link patch, Iris's checks and the combined loader + app image.

Run: .venv/Scripts/python.exe -m unittest discover -s tools/tests
"""
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import motus_image as R  # noqa: E402

APP = 0x08004000


def raw_app(length=4000, version="0.16.0", board=3001, base=APP):
    """An app .bin as the linker leaves it: vectors, a header with length and CRC 0, commit erased."""
    img = bytearray((i * 7 + 1) & 0xFF for i in range(length))
    struct.pack_into("<II", img, 0, 0x2000C000, base + 0x301)
    hdr = bytearray(64)
    struct.pack_into("<IHHI", hdr, 0, R.MAGIC, 1, board, 0)
    hdr[12:12 + len(version)] = version.encode()
    struct.pack_into("<III", hdr, 28, 0, 0, R.ERASED)
    img[R.HEADER_OFFSET:R.HEADER_OFFSET + 64] = hdr
    return bytes(img)


class Layout(unittest.TestCase):
    def test_app_area_stops_below_the_settings_page_everywhere(self):
        """The loader, the app linker script, this tool and Iris agree on the app area, which leaves out the last
        2 KB page (STM32duino's EEPROM emulation, the settings)."""
        import re
        root = Path(__file__).resolve().parents[2]
        base, app_max, slot = R.BOARDS[3001]
        self.assertEqual((base, slot), (0x08004000, 0x4000))
        self.assertEqual(base + app_max, 0x08000000 + 256 * 1024 - 2048)
        loader = (root / "firmware" / "loader" / "src" / "main.cpp").read_text(encoding="utf-8")
        m = re.search(r"Layout kLayout\{0x08000000u, 256u \* 1024u, 0x08004000u, 2048u, 3001, kReleasePubKey, (\d+)u\}", loader)
        self.assertIsNotNone(m)
        self.assertEqual(int(m.group(1)), R.EEPROM_PAGE)
        ld = (root / "firmware" / "motus" / "boards" / "STM32_MKS_ROBIN_E3" / "ldscript_oac_app.ld").read_text(encoding="utf-8")
        self.assertIn(f"LENGTH = LD_MAX_SIZE - LD_FLASH_OFFSET - {R.EEPROM_PAGE}", ld)
        fw = (root / "firmware" / "iris" / "src" / "core" / "MotusFw.cpp").read_text(encoding="utf-8")
        self.assertIn('{3001, "robin_e3", 0x08004000u, 256u * 1024u - 0x4000u - 2048u}', fw)


class LoaderId(unittest.TestCase):
    def test_reads_the_id_from_openocd_output(self):
        """The robin_e3 upload check (scripts/oac_image.py) reads OACMLDR1 from OpenOCD's mdw words (little-endian)."""
        out = "Info : stm32f1x.cpu: hardware has 6 breakpoints\n0x08000040: 4d43414f 3152444c \n"
        self.assertEqual(R.loader_id_from_mdw(out), R.LOADER_ID)
        retired = "0x08000040: 4546414f 3152444c \n"  # the loader id before the rename: not this loader
        self.assertNotEqual(R.loader_id_from_mdw(retired), R.LOADER_ID)
        old = "0x08000040: 20004a3d 0800a1b1 \n"  # an old app's code there: not the loader
        self.assertNotEqual(R.loader_id_from_mdw(old), R.LOADER_ID)
        self.assertIsNone(R.loader_id_from_mdw("Error: open failed\n"))

    def test_built_loader_carries_the_id(self):
        loader = Path(__file__).resolve().parents[2] / "firmware" / "loader" / ".pio" / "build" / "robin_e3_loader" / "firmware.bin"
        if not loader.exists():
            self.skipTest("loader not built")
        self.assertEqual(loader.read_bytes()[0x40:0x48], R.LOADER_ID)


class ImageCrc(unittest.TestCase):
    def test_shared_vector(self):
        # The same vector as firmware/iris/test/test_core/test_loader.cpp LoaderImage.ImageCrcSharedVector.
        self.assertEqual(R.image_crc(bytes(i & 0xFF for i in range(0x300))), 0xA2359668)

    def test_commit_marker_does_not_change_it(self):
        img = bytearray(R.patch(raw_app()))
        crc = R.image_crc(img)
        struct.pack_into("<I", img, R.COMMIT_AT, R.COMMITTED)
        self.assertEqual(R.image_crc(img), crc)


class Patch(unittest.TestCase):
    def test_pads_and_fills(self):
        img = R.patch(raw_app(4001))
        self.assertEqual(len(img) % 4, 0)
        self.assertEqual(img[-3:], b"\xff\xff\xff")
        h = R.parse_header(img)
        self.assertEqual(h["length"], len(img))
        self.assertEqual(h["version"], "0.16.0")
        self.assertIsNone(R.check(img, 3001))

    def test_no_header_refused(self):
        with self.assertRaises(R.ImageError):
            R.patch(b"\x00" * 4096)

    def test_retired_magic_refused(self):
        img = bytearray(R.patch(raw_app()))
        struct.pack_into("<I", img, R.HEADER_OFFSET, 0x4846414F)  # the header magic before the rename
        self.assertIn("no OACH header", R.check(bytes(img), 3001))
        with self.assertRaises(R.ImageError):
            R.patch(bytes(img))


class Check(unittest.TestCase):
    def test_refusals(self):
        good = R.patch(raw_app())
        self.assertIn("board 3002", R.check(R.patch(raw_app(board=3002)), 3001))
        self.assertIn("does not match", R.check(good + b"\0\0\0\0", 3001))
        bad = bytearray(good)
        bad[3000] ^= 1
        self.assertEqual(R.check(bytes(bad), 3001), "CRC mismatch")
        self.assertIn("vectors", R.check(R.patch(raw_app(base=0x08000000)), 3001))  # an image linked for 0x08000000
        high = bytearray(raw_app())
        struct.pack_into("<I", high, 0, 0x2000C004)  # a stack above the F103RC's 48 KB
        self.assertIn("vectors", R.check(R.patch(bytes(high)), 3001))

    def test_ram_end_matches_the_shared_core(self):
        root = Path(__file__).resolve().parents[2]
        src = (root / "firmware" / "common" / "oac_loader" / "src" / "OacImage.cpp").read_text(encoding="utf-8")
        self.assertIn("return boardId == 3001 ? 0x%08Xu" % R.RAM_END[3001], src)


class Combine(unittest.TestCase):
    LOADER = struct.pack("<II", 0x2000C000, 0x08000101) + b"\x11" * 15000

    def test_layout(self):
        app = R.patch(raw_app())
        full = R.combine(self.LOADER, app)
        self.assertEqual(len(full), 0x4000 + len(app))
        self.assertEqual(full[:len(self.LOADER)], self.LOADER)
        self.assertEqual(set(full[len(self.LOADER):0x4000]), {0xFF})
        self.assertEqual(full[0x4000:], app)
        # The combined image itself is never an app image (Iris refuses it).
        self.assertIsNotNone(R.check(full, 3001))

    def test_refusals(self):
        app = R.patch(raw_app())
        with self.assertRaises(R.ImageError):
            R.combine(self.LOADER + b"\0" * 0x4000, app)  # loader too big
        with self.assertRaises(R.ImageError):
            R.combine(self.LOADER, raw_app())  # app not patched (CRC 0)
        with self.assertRaises(R.ImageError):
            R.combine(struct.pack("<II", 0x2000C000, 0x08004301) + b"\0" * 100, app)  # not a loader


if __name__ == "__main__":
    unittest.main()
