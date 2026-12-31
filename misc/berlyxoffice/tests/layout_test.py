"""Check native load segments byte for byte against the linked application."""

from pathlib import Path
import ctypes as c
import struct
import sys
import runpy

lib = c.CDLL("libzstd.so.1")
decode = lib.ZSTD_decompress
decode.argtypes = [c.c_void_p, c.c_size_t, c.c_void_p, c.c_size_t]
decode.restype = c.c_size_t


def segments(data):
    ph = struct.unpack_from("<Q", data, 32)[0]
    width, count = struct.unpack_from("<HH", data, 54)
    for i in range(count):
        kind, flags, offset, address, _, size, mem, _ = struct.unpack_from(
            "<II6Q", data, ph + i * width
        )
        if kind == 1 and size:
            assert size <= mem and address >= 0x4000000 and flags & 3 != 3
            yield memoryview(data)[offset : offset + size]


def check(elf, folder):
    manifest = runpy.run_path(str(folder / "install.py"))["MANIFEST"]
    parts = iter(name for name, _, _ in manifest if name.endswith(".zst"))
    recovered = 0
    output = c.create_string_buffer(256 * 1024)
    for segment in segments(elf.read_bytes()):
        pos = 0
        while pos < len(segment):
            data = (folder / next(parts)).read_bytes()
            cursor = 0
            while cursor < len(data):
                (size,) = struct.unpack_from("<I", data, cursor)
                cursor += 4
                frame = data[cursor : cursor + size]
                assert len(frame) == size and size > 0
                written = decode(output, len(output), frame, size)
                assert written == min(len(output), len(segment) - pos)
                assert output.raw[:written] == segment[pos : pos + written]
                pos += written
                cursor += size
            assert cursor == len(data)
        assert len(segment) == pos
        recovered += pos
    assert next(parts, None) is None and recovered > 0
    print(f"PASS verified {recovered:,} loadable bytes against the linked ELF")


if __name__ == "__main__":
    check(Path(sys.argv[1]), Path(sys.argv[2]))
