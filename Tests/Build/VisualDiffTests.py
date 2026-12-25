"""Tests for Ursa capture pixel comparison and baseline compression."""

from pathlib import Path
import json
import struct
import subprocess
from unittest.mock import patch
import sys
import tempfile
import unittest
import zlib


ENGINE = Path(__file__).absolute().parents[2]
sys.path.insert(0, str(ENGINE / "Tools"))

from VisualDiff import compare_images, compress_capture

sys.path.insert(0, str(ENGINE / "Tests/Integration"))
import VisualCheckpoints


PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"


def _chunk(kind, payload):
    checksum = zlib.crc32(payload, zlib.crc32(kind)) & 0xffffffff
    return struct.pack(">I", len(payload)) + kind + payload + struct.pack(">I", checksum)


def _stored_deflate(rows):
    """Match FrameImage.cpp's zlib stream made from uncompressed DEFLATE blocks."""
    stream = bytearray(b"\x78\x01")
    offset = 0
    while offset < len(rows):
        count = min(65535, len(rows) - offset)
        inverse = (~count) & 0xffff
        stream.append(1 if offset + count == len(rows) else 0)
        stream.extend(struct.pack("<HH", count, inverse))
        stream.extend(rows[offset:offset + count])
        offset += count
    stream.extend(struct.pack(">I", zlib.adler32(rows) & 0xffffffff))
    return bytes(stream)


def _make_png(width, height, pixels, *, compressed=False, filters=None, ihdr=None,
              idat=None, omit_iend=False, trailing=b""):
    row_bytes = width * 4
    if filters is None:
        filters = [0] * height
    rows = bytearray()
    for y in range(height):
        rows.append(filters[y])
        rows.extend(pixels[y * row_bytes:(y + 1) * row_bytes])
    scanlines = bytes(rows)
    if idat is None:
        idat = zlib.compress(scanlines) if compressed else _stored_deflate(scanlines)
    if ihdr is None:
        ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    encoded = PNG_SIGNATURE + _chunk(b"IHDR", ihdr) + _chunk(b"IDAT", idat)
    if not omit_iend:
        encoded += _chunk(b"IEND", b"")
    return encoded + trailing


def _uniform_pixels(width, height, color=(11, 22, 33, 255)):
    return bytearray(bytes(color) * (width * height))


def _set_pixel(pixels, width, x, y, color):
    offset = (y * width + x) * 4
    pixels[offset:offset + 4] = bytes(color)


class VisualDiffTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="UrsaVisualDiffTests-")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)

    def write(self, relative, data):
        path = self.root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        return path

    def test_record_requires_agreement_and_comparison_preserves_baselines(self):
        first = _make_png(2, 1, _uniform_pixels(2, 1))
        second = _make_png(2, 1, _uniform_pixels(2, 1, (1, 2, 3, 255)))
        self.write("a/Frame-7.png", first)
        self.write("b/Frame-7.png", second)
        args = (self.root, "Probe", {7: "Launch"}, ["a/", "b/"])
        baseline = self.root / "Baselines/Probe/Launch.png"
        with patch.object(VisualCheckpoints, "__file__", str(self.root / "VisualCheckpoints.py")):
            with self.assertRaises(AssertionError):
                VisualCheckpoints.verify_captures(*args, record=True)
            self.assertFalse(baseline.exists())
            self.write("b/Frame-7.png", first)
            VisualCheckpoints.verify_captures(*args, record=True)
            saved = baseline.read_bytes()
            VisualCheckpoints.verify_captures(*args)
            self.write("b/Frame-7.png", second)
            with self.assertRaises(AssertionError):
                VisualCheckpoints.verify_captures(*args)
            self.assertEqual(baseline.read_bytes(), saved)
            report = json.loads((self.root / "VisualDiff.json").read_text(encoding="utf-8"))
            self.assertFalse(report["passed"])
            self.assertTrue(report["checkpoints"][0]["passed"])
            self.assertEqual(report["checkpoints"][1]["diffRect"], {"x": 0, "y": 0, "width": 2, "height": 1})

    def test_cli_reports_json_and_fails_on_differences(self):
        baseline = self.write("baseline.png", _make_png(1, 1, bytes([1, 2, 3, 255])))
        actual = self.write("actual.png", _make_png(1, 1, bytes([1, 2, 4, 255])))
        for image, status in ((baseline, 0), (actual, 1), (self.root / "missing.png", 1)):
            command = [sys.executable, ENGINE / "Tools/VisualDiff.py", baseline, image]
            run = subprocess.run(command, capture_output=True, text=True)
            self.assertEqual(run.returncode, status, run.stderr)
            self.assertEqual(json.loads(run.stdout), compare_images(baseline, image))

    def test_identical_stored_and_zlib_frames_pass(self):
        width, height = 4, 3
        pixels = bytearray(range(width * height * 4))
        stored = self.write("Stored.png", _make_png(width, height, pixels))
        compressed = self.write("Compressed.png", _make_png(width, height, pixels, compressed=True))

        expected = {
            "passed": True,
            "changedPixels": 0,
            "diffRect": None,
            "baselineSize": [width, height],
            "actualSize": [width, height],
        }
        self.assertEqual(compare_images(compressed, stored), expected)
        self.assertEqual(compare_images(stored, compressed), expected)

    def test_changed_pixels_and_minimal_bounding_rectangle(self):
        width, height = 9, 7
        baseline_pixels = _uniform_pixels(width, height)
        actual_pixels = bytearray(baseline_pixels)
        _set_pixel(actual_pixels, width, 2, 1, (99, 22, 33, 255))
        _set_pixel(actual_pixels, width, 2, 1, (99, 88, 33, 255))
        _set_pixel(actual_pixels, width, 6, 1, (11, 22, 99, 255))
        _set_pixel(actual_pixels, width, 3, 4, (11, 99, 33, 255))
        _set_pixel(actual_pixels, width, 5, 4, (11, 22, 33, 128))

        baseline = self.write("Baseline.png", _make_png(width, height, baseline_pixels))
        actual = self.write("Actual.png", _make_png(width, height, actual_pixels, compressed=True))

        self.assertEqual(compare_images(baseline, actual), {
            "passed": False,
            "changedPixels": 4,
            "diffRect": {"x": 2, "y": 1, "width": 5, "height": 4},
            "baselineSize": [width, height],
            "actualSize": [width, height],
        })

    def test_single_bottom_right_pixel_uses_top_left_origin(self):
        width, height = 5, 4
        baseline_pixels = _uniform_pixels(width, height)
        actual_pixels = bytearray(baseline_pixels)
        _set_pixel(actual_pixels, width, width - 1, height - 1, (1, 2, 3, 4))

        baseline = self.write("Baseline.png", _make_png(width, height, baseline_pixels))
        actual = self.write("Actual.png", _make_png(width, height, actual_pixels))

        result = compare_images(baseline, actual)
        self.assertFalse(result["passed"])
        self.assertEqual(result["changedPixels"], 1)
        self.assertEqual(result["diffRect"], {"x": 4, "y": 3, "width": 1, "height": 1})
        self.assertNotIn("error", result)

    def test_large_sparse_difference_is_counted_exactly(self):
        width, height = 1024, 720
        baseline_pixels = _uniform_pixels(width, height, (7, 11, 13, 255))
        actual_pixels = bytearray(baseline_pixels)
        changed = ((5, 6), (1000, 700), (500, 350), (17, 699))
        for x, y in changed:
            _set_pixel(actual_pixels, width, x, y, (250, 11, 13, 255))

        baseline = self.write("Baseline.png", _make_png(width, height, baseline_pixels, compressed=True))
        actual = self.write("Actual.png", _make_png(width, height, actual_pixels))

        result = compare_images(baseline, actual)
        self.assertFalse(result["passed"])
        self.assertEqual(result["changedPixels"], len(changed))
        self.assertEqual(result["diffRect"], {"x": 5, "y": 6, "width": 996, "height": 695})
        self.assertEqual(result["baselineSize"], [width, height])
        self.assertEqual(result["actualSize"], [width, height])

    def test_missing_images_fail_with_known_sizes(self):
        valid = self.write("Actual.png", _make_png(2, 1, _uniform_pixels(2, 1)))
        missing_baseline = self.root / "Missing baseline.png"

        result = compare_images(missing_baseline, valid)
        self.assertFalse(result["passed"])
        self.assertIsNone(result["changedPixels"])
        self.assertIsNone(result["diffRect"])
        self.assertEqual(result["baselineSize"], [0, 0])
        self.assertEqual(result["actualSize"], [2, 1])
        self.assertIn("Baseline image is missing", result["error"])

        valid_baseline = self.write("Baseline.png", _make_png(2, 1, _uniform_pixels(2, 1)))
        result = compare_images(valid_baseline, self.root / "Missing actual.png")
        self.assertFalse(result["passed"])
        self.assertIsNone(result["changedPixels"])
        self.assertEqual(result["baselineSize"], [2, 1])
        self.assertEqual(result["actualSize"], [0, 0])
        self.assertIn("Actual image is missing", result["error"])

    def test_corrupt_and_unsupported_pngs_fail_explicitly(self):
        width, height = 3, 2
        pixels = _uniform_pixels(width, height)
        valid = _make_png(width, height, pixels)
        bad_crc = bytearray(valid)
        bad_crc[41] ^= 1
        fixtures = (
            ("short", b"bad", "truncated"),
            ("signature", b"not a png" + bytes(8), "invalid signature"),
            ("no IEND", valid[:-12], "truncated"),
            ("bad CRC", bytes(bad_crc), "CRC mismatch"),
            ("bad zlib", _make_png(width, height, pixels, idat=b"not a zlib stream"), "IDAT zlib"),
            ("filter", _make_png(width, height, pixels, filters=[0, 1]), "filter 1"),
            ("color type", _make_png(width, height, pixels, ihdr=struct.pack(
                ">IIBBBBB", width, height, 8, 2, 0, 0, 0)), "RGBA8"),
            ("trailing data", _make_png(width, height, pixels, trailing=b"x"), "trailing data"),
        )
        actual = self.write("Actual.png", valid)

        for name, data, message in fixtures:
            with self.subTest(name=name):
                baseline = self.write(f"{name}.png", data)
                result = compare_images(baseline, actual)
                self.assertFalse(result["passed"])
                self.assertIsNone(result["changedPixels"])
                self.assertIsNone(result["diffRect"])
                self.assertEqual(result["baselineSize"], [0, 0])
                self.assertEqual(result["actualSize"], [width, height])
                self.assertIn(message, result["error"])

    def test_size_mismatch_fails_without_pixel_comparison(self):
        baseline = self.write("Baseline.png", _make_png(3, 2, _uniform_pixels(3, 2)))
        actual = self.write("Actual.png", _make_png(2, 3, _uniform_pixels(2, 3)))

        result = compare_images(baseline, actual)
        self.assertFalse(result["passed"])
        self.assertIsNone(result["changedPixels"])
        self.assertIsNone(result["diffRect"])
        self.assertEqual(result["baselineSize"], [3, 2])
        self.assertEqual(result["actualSize"], [2, 3])
        self.assertIn("size mismatch", result["error"].lower())

    def test_compress_capture_is_lossless_deterministic_and_atomic(self):
        width, height = 96, 64
        pixels = bytearray()
        for y in range(height):
            for x in range(width):
                pixels.extend(((x * 7 + y * 3) & 255, (x * 2 + y * 11) & 255, ((x ^ y) * 5) & 255, 255))
        source = self.write("Source.png", _make_png(width, height, pixels))
        reference = self.write("Reference.png", _make_png(width, height, pixels, compressed=True))
        destination = self.root / "generated" / "baselines" / "Baseline.png"
        destination.parent.mkdir(parents=True)
        destination.write_bytes(b"stale")

        compress_capture(source, destination)

        self.assertLess(destination.stat().st_size, source.stat().st_size)
        self.assertEqual(compare_images(destination, source), {
            "passed": True,
            "changedPixels": 0,
            "diffRect": None,
            "baselineSize": [width, height],
            "actualSize": [width, height],
        })
        self.assertTrue(compare_images(destination, reference)["passed"])

        repeated = self.root / "Repeated.png"
        compress_capture(destination, repeated)
        self.assertEqual(repeated.read_bytes(), destination.read_bytes())

        compress_capture(destination, destination)
        self.assertTrue(compare_images(destination, reference)["passed"])

    def test_compress_capture_rejects_corrupt_input_without_touching_destination(self):
        valid = _make_png(2, 1, _uniform_pixels(2, 1))
        corrupt = self.write("Corrupt.png", valid[:-1])
        destination = self.write("Existing.png", b"keep")

        with self.assertRaisesRegex(ValueError, "truncated"):
            compress_capture(corrupt, destination)
        self.assertEqual(destination.read_bytes(), b"keep")


if __name__ == "__main__":
    unittest.main()
