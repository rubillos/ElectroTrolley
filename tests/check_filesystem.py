#!/usr/bin/env python3
"""Check SPIFFS layout and recover every file through its on-disk page indexes."""
from pathlib import Path
import struct
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "tools"))
from spiffs_image import build_image


def read_image(image):
    """Read the Arduino SDK's fixed SPIFFS layout independently of spiffsgen."""
    page_size, block_size = 256, 4096
    headers, indexes, data_pages = {}, {}, {}
    for block in range(len(image) // block_size):
        start = block * block_size
        magic = struct.unpack_from("<H", image, start + 252)[0]
        assert magic == ((0x20140529 ^ page_size ^ (len(image) // block_size - block)) & 0xFFFF)
        for slot in range(1, block_size // page_size):
            offset = start + slot * page_size
            page = image[offset:offset + page_size]
            obj, span, flags = struct.unpack_from("<HHB", page)
            if obj == 0xFFFF:
                continue
            assert struct.unpack_from("<H", image, start + (slot - 1) * 2)[0] == obj
            if obj & 0x8000:
                assert flags == 0xF8
                obj &= 0x7FFF
                if span == 0:
                    size = struct.unpack_from("<I", page, 8)[0]
                    assert page[12] == 1  # File object.
                    name = page[13:45].split(b"\0", 1)[0].decode()
                    assert page[45:49] == bytes(4)  # SDK metadata length.
                    headers[obj] = (name, size)
                first_index = 49 if span == 0 else 8
                pointers = [struct.unpack_from("<H", page, i)[0] for i in range(first_index, 255, 2)]
                indexes.setdefault(obj, {})[span] = [pointer for pointer in pointers if pointer != 0xFFFF]
            else:
                assert flags == 0xFC
                data_pages[offset // page_size] = (obj, span, page[5:])

    files = {}
    for obj, (name, size) in headers.items():
        pointers = [pointer for span in sorted(indexes[obj]) for pointer in indexes[obj][span]]
        assert len(pointers) == (size + 250) // 251
        chunks = []
        for span, pointer in enumerate(pointers):
            page_obj, page_span, payload = data_pages[pointer]
            assert page_obj == obj and page_span == span
            chunks.append(payload)
        files[name] = b"".join(chunks)[:size]
    return files


with tempfile.TemporaryDirectory(prefix="trolley-filesystem-") as temporary:
    folder = Path(temporary)
    data = folder / "sound files"
    data.mkdir()
    (data / "effects").mkdir()
    (data / ".cache").mkdir()
    expected = {
        "/empty.wav": b"",
        "/short.wav": b"a small sound",
        "/effects/long.mp3": bytes(range(256)) * 180,  # Multiple blocks and index pages.
    }
    for name, payload in expected.items():
        (data / name.lstrip("/")).write_bytes(payload)
    (data / ".DS_Store").write_bytes(b"Finder metadata")
    (data / ".cache/ignored.mp3").write_bytes(b"not an audio asset")
    output = folder / "build output" / "spiffs.bin"
    assert build_image(data, output, 0x20000) == len(expected)
    original = output.read_bytes()
    assert len(original) == 0x20000 and read_image(original) == expected
    build_image(data, output, 0x20000)
    assert output.read_bytes() == original

    # Failed packing must not replace a valid image with a partial one.
    try:
        build_image(data, output, 4096)
        raise AssertionError("Overfull image was accepted")
    except ValueError as error:
        assert "exceed" in str(error)
    assert output.read_bytes() == original
    long_name = data / ("x" * 31)
    long_name.write_bytes(b"name too long including the root slash")
    try:
        build_image(data, output, 0x20000)
        raise AssertionError("Overlong filename was accepted")
    except ValueError as error:
        assert "filename" in str(error)
    assert output.read_bytes() == original

    # Round-trip the actual music and effects with the configured partition size.
    partition = next(line.split(",") for line in (root / "tinyuf2-large.csv").read_text().splitlines()
                     if line.startswith("spiffs,"))
    size = int(partition[4], 0)
    build_image(root / "data", output, size)
    expected = {
        "/" + path.relative_to(root / "data").as_posix(): path.read_bytes()
        for path in (root / "data").rglob("*")
        if path.is_file() and not any(part.startswith(".") for part in path.relative_to(root / "data").parts)
    }
    assert len(output.read_bytes()) == size
    assert read_image(output.read_bytes()) == expected
    print(f"Filesystem checks passed: {len(expected)} project audio files round-trip, SDK layout/magic, repeatable packing, hidden files, capacity and filename errors.")
