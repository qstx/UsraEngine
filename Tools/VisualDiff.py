"""Pixel comparison and lossless recompression for Ursa frame captures.

Frame captures are RGBA8, non-interlaced PNGs with filter type 0 on every row.
The original writer stores the scanline bytes in uncompressed DEFLATE blocks;
baselines may contain the same scanline bytes compressed with zlib.
"""

from pathlib import Path
from typing import NamedTuple
import os
import struct
import tempfile
import zlib


_PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"
_MAX_CAPTURE_BYTES = 256 * 1024 * 1024


class _CaptureError(ValueError):
    pass


class _DecodedCapture(NamedTuple):
    width: int
    height: int
    rows: bytes


def _read_capture(path, role):
    try:
        data = path.read_bytes()
    except FileNotFoundError:
        raise _CaptureError(f"{role} image is missing: {path}") from None
    except OSError as error:
        detail = error.strerror or str(error)
        raise _CaptureError(f"Unable to read {role.lower()} image '{path}': {detail}") from None
    return _decode_png(data, role)


def _decode_png(data, role):
    if len(data) < 8:
        raise _CaptureError(f"{role} PNG is truncated")
    if not data.startswith(_PNG_SIGNATURE):
        raise _CaptureError(f"{role} PNG has an invalid signature")

    # The engine writes only IHDR, IDAT and IEND. Reject unsupported variants
    # explicitly, especially row filters that cannot be compared as raw pixels.
    offset = 8
    width = height = 0
    parts = []
    while True:
        if offset + 12 > len(data):
            raise _CaptureError(f"{role} PNG is truncated at byte {offset}")
        length, kind = struct.unpack_from(">I4s", data, offset)
        end = offset + 8 + length
        if end + 4 > len(data):
            raise _CaptureError(f"{role} PNG is truncated in {kind!r}")
        if zlib.crc32(memoryview(data)[offset + 4:end]) != struct.unpack_from(">I", data, end)[0]:
            raise _CaptureError(f"{role} PNG has a CRC mismatch in {kind!r}")
        payload = memoryview(data)[offset + 8:end]
        offset = end + 4
        if not width:
            if kind != b"IHDR" or length != 13:
                raise _CaptureError(f"{role} PNG requires a valid IHDR")
            width, height, depth, color, compression, method, interlace = struct.unpack(">IIBBBBB", payload)
            if not width or not height or width * height * 4 > _MAX_CAPTURE_BYTES:
                raise _CaptureError(f"{role} PNG dimensions are empty or exceed the 256 MiB capture limit")
            if (depth, color, compression, method, interlace) != (8, 6, 0, 0, 0):
                raise _CaptureError(f"{role} PNG must be non-interlaced RGBA8")
        elif kind == b"IDAT":
            parts.append(payload)
        elif kind == b"IEND" and length == 0 and parts:
            if offset != len(data):
                raise _CaptureError(f"{role} PNG has trailing data after IEND")
            break
        else:
            raise _CaptureError(f"{role} PNG has an invalid or unsupported chunk {kind!r}")

    stride = width * 4 + 1
    expected = stride * height
    stream = zlib.decompressobj()
    try:
        rows = stream.decompress(b"".join(parts), expected + 1)
    except zlib.error as error:
        raise _CaptureError(f"{role} PNG has an invalid IDAT zlib stream: {error}") from None
    if not stream.eof or stream.unused_data or len(rows) != expected:
        raise _CaptureError(f"{role} PNG IDAT has invalid or incomplete scanline data")
    for y in range(height):
        if rows[y * stride]:
            raise _CaptureError(f"{role} PNG uses unsupported filter {rows[y * stride]} on row {y}")
    return _DecodedCapture(width, height, rows)


def _make_chunk(kind, payload):
    checksum = zlib.crc32(payload, zlib.crc32(kind)) & 0xffffffff
    return struct.pack(">I", len(payload)) + kind + payload + struct.pack(">I", checksum)


def _encode_png(width, height, compressed_rows):
    header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    return b"".join((
        _PNG_SIGNATURE,
        _make_chunk(b"IHDR", header),
        _make_chunk(b"IDAT", compressed_rows),
        _make_chunk(b"IEND", b""),
    ))


def _failed_result(baseline_size, actual_size, error):
    return {
        "passed": False,
        "changedPixels": None,
        "diffRect": None,
        "baselineSize": baseline_size,
        "actualSize": actual_size,
        "error": error,
    }


def compare_images(baseline: Path, actual: Path) -> dict:
    """Compare two RGBA8/filter-0 Ursa captures pixel for pixel.

    Missing, unreadable, malformed, or unsupported captures and size mismatches
    return a failed result with changedPixels None, diffRect None, and error set.
    An unknown size is reported as [0, 0]. Valid captures of different pixels
    return passed False with the exact changed pixel count and tight bounding
    rectangle; that is a comparison result, so error is omitted.
    """
    baseline_size = [0, 0]
    actual_size = [0, 0]
    baseline_image = None
    actual_image = None
    errors = []

    try:
        baseline_image = _read_capture(Path(baseline), "Baseline")
        baseline_size = [baseline_image.width, baseline_image.height]
    except _CaptureError as error:
        errors.append(str(error))

    try:
        actual_image = _read_capture(Path(actual), "Actual")
        actual_size = [actual_image.width, actual_image.height]
    except _CaptureError as error:
        errors.append(str(error))

    if errors:
        return _failed_result(baseline_size, actual_size, "; ".join(errors))

    if baseline_size != actual_size:
        return _failed_result(
            baseline_size,
            actual_size,
            f"Image size mismatch: baseline is {baseline_size[0]}x{baseline_size[1]}, "
            f"actual is {actual_size[0]}x{actual_size[1]}",
        )

    width = baseline_image.width
    height = baseline_image.height
    baseline_rows = baseline_image.rows
    actual_rows = actual_image.rows
    if baseline_rows == actual_rows:
        return {
            "passed": True,
            "changedPixels": 0,
            "diffRect": None,
            "baselineSize": baseline_size,
            "actualSize": actual_size,
        }

    stride = width * 4 + 1
    changed_pixels = 0
    min_x, min_y, max_x, max_y = width, height, -1, -1
    for y in range(height):
        start = y * stride + 1
        end = start + width * 4
        left = baseline_rows[start:end]
        right = actual_rows[start:end]
        if left == right:
            continue
        min_y = min(min_y, y)
        max_y = y
        # Compare one complete RGBA pixel at a time, including alpha.
        for x, (a, b) in enumerate(zip(memoryview(left).cast("I"), memoryview(right).cast("I"))):
            if a != b:
                changed_pixels += 1
                min_x = min(min_x, x)
                max_x = max(max_x, x)

    return {
        "passed": False,
        "changedPixels": changed_pixels,
        "diffRect": {
            "x": min_x,
            "y": min_y,
            "width": max_x - min_x + 1,
            "height": max_y - min_y + 1,
        },
        "baselineSize": baseline_size,
        "actualSize": actual_size,
    }


def compress_capture(source: Path, destination: Path) -> None:
    """Losslessly recompress an Ursa capture into a zlib-compressed PNG baseline.

    Invalid captures raise ValueError. The destination is replaced atomically,
    and may be the same path as source.
    """
    source = Path(source)
    destination = Path(destination)
    capture = _read_capture(source, "Source")
    compressed_rows = zlib.compress(capture.rows, level=9)
    encoded = _encode_png(capture.width, capture.height, compressed_rows)

    destination.parent.mkdir(parents=True, exist_ok=True)
    descriptor, temporary_name = tempfile.mkstemp(
        prefix=f".{destination.name}.",
        suffix=".tmp",
        dir=str(destination.parent),
    )
    try:
        with os.fdopen(descriptor, "wb") as stream:
            stream.write(encoded)
        os.replace(temporary_name, destination)
    except BaseException:
        try:
            os.unlink(temporary_name)
        except FileNotFoundError:
            pass
        raise


if __name__ == "__main__":
    import argparse
    import json

    parser = argparse.ArgumentParser(description="Compare two Ursa frame captures and print the pixel difference as JSON.")
    parser.add_argument("baseline", type=Path)
    parser.add_argument("actual", type=Path)
    args = parser.parse_args()
    result = compare_images(args.baseline, args.actual)
    print(json.dumps(result))
    raise SystemExit(0 if result["passed"] else 1)
