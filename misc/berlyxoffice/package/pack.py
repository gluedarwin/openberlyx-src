#!/usr/bin/env python3
"""Build the per-user OpenBerlyx package for a fixed-address static musl binary."""

import argparse
import ctypes as c
from pathlib import Path
import hashlib
import os
import struct
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
LIMIT = 2**21
zstd = c.CDLL("libzstd.so.1")
zstd.ZSTD_compress.argtypes = [c.c_void_p, c.c_size_t, c.c_void_p, c.c_size_t, c.c_int]
zstd.ZSTD_compress.restype = c.c_size_t


def compress(raw):
    dest = c.create_string_buffer(len(raw) + 65536)
    n = zstd.ZSTD_compress(dest, len(dest), raw, len(raw), 5)
    if n > len(dest):
        raise ValueError("could not compress application")
    return dest.raw[:n]


def layout(data, folder):
    if data[:7] != b"\x7fELF\x02\x01\x01" or struct.unpack_from("<HH", data, 16) != (
        2,
        62,
    ):
        raise ValueError("expected an x86-64 non-PIE static ELF")
    entry, ph = struct.unpack_from("<QQ", data, 24)
    size, count = struct.unpack_from("<HH", data, 54)
    if size != 56 or not 1 <= count <= 64:
        raise ValueError("unexpected program header")
    regions, parts, names = [], [], []
    lo = phdr = 0
    executable = False
    # Group small independently decodable frames in each filesystem slot.
    # The GUI can yield to the compositor between frames during a cold start.
    for i in range(count):
        kind, flags, offset, va, _, length, mem, _ = struct.unpack_from(
            "<II6Q", data, ph + i * size
        )
        if kind in (2, 3):
            raise ValueError("dynamic application")
        if kind != 1 or not mem:
            continue
        base, end = va & ~4095, (va + mem + 4095) & ~4095
        if (
            base < max(lo, 0x4000000)
            or end > 0xC000000
            or flags & 3 == 3
            or length > mem
            or offset + length > len(data)
            or va % 4096 != offset % 4096
        ):
            raise ValueError("unsupported segment layout")
        lo = end
        if offset <= ph and ph + count * size <= offset + length:
            phdr = va + ph - offset
        if flags & 1 and va <= entry < va + length:
            executable = True
        prot = (flags & 1) * 4 + (flags & 2) + (flags >> 2 & 1)
        regions.append(f"{{{base},{end-base},{prot}}}")
        cursor = 0
        while cursor < length:
            n = 0
            raw = bytearray()
            while cursor + n < length:
                size_in = min(256 * 1024, length - cursor - n)
                start = offset + cursor + n
                frame = compress(data[start : start + size_in])
                if len(raw) + 4 + len(frame) >= LIMIT:
                    break
                raw.extend(struct.pack("<I", len(frame)))
                raw.extend(frame)
                n += size_in
            leaf = f"bo-{len(names):02d}.zst"
            (folder / leaf).write_bytes(raw)
            names.append(leaf)
            parts.append(f'{{ROOT "{leaf}",{va+cursor},{n},{len(raw)}}}')
            cursor += n
    if not phdr or not executable or len(names) > 30:
        raise ValueError("application does not fit this OpenBerlyx build")
    return (
        f"""#define BO_ENTRY {entry}
#define BO_PHDR {phdr}
#define BO_PHNUM {count}
static const struct region regions[] = {{{','.join(regions)}}};
static const struct part parts[] = {{{','.join(parts)}}};
""",
        names,
    )


def build(binary, folder, cc, test_root=False):
    folder.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        layout_h, names = layout(binary.read_bytes(), folder)
        Path(tmp, "layout.h").write_text(layout_h)
        args = [
            cc,
            "-I" + tmp,
            "-std=gnu11",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-Os",
            "-s",
        ]
        if test_root:
            args.append(f'-DROOT="{folder.resolve()}/"')
        for leaf, flags in [
            ("berlyxoffice", ["-fPIE", "-pie"]),
            ("office-native.so", ["-DGUI", "-fPIC", "-shared"]),
        ]:
            subprocess.run(
                [
                    *args,
                    *flags,
                    str(HERE / "launch.c"),
                    "-ldl",
                    "-o",
                    str(folder / leaf),
                ],
                check=True,
            )
    (folder / "office.lua").write_bytes((HERE / "office.lua").read_bytes())
    manifest = []
    for leaf in ["berlyxoffice", "office-native.so", "office.lua", *names]:
        body = (folder / leaf).read_bytes()
        if len(body) >= LIMIT:
            raise ValueError("guest file too large")
        manifest.append((leaf, len(body), hashlib.sha256(body).hexdigest()))
    package = (
        (HERE / "install.py")
        .read_text()
        .replace("MANIFEST = []", "MANIFEST = " + repr(manifest))
    )
    (folder / "install.py").write_text(package)
    version = next(line.split('"')[1] for line in package.splitlines() if line.startswith("VERSION = "))
    index = [version, *(f"{leaf}\t{size}\t{digest}" for leaf, size, digest in manifest)]
    (folder / "office.tsv").write_text("\n".join(index) + "\n", encoding="ascii")
    print(f"{len(manifest)} files, {sum(row[1] for row in manifest):,} bytes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--cc", default=os.environ.get("MUSL_CC", "musl-gcc"))
    parser.add_argument(
        "--test-root",
        action="store_true",
        help="link against test directory instead of /Home/.fix",
    )
    a = parser.parse_args()
    build(a.elf, a.out, a.cc, a.test_root)
