"""Pack the verified GCC distribution for the native OB ELF loader."""
import ctypes as c
import hashlib
from pathlib import Path
import posixpath
import struct
import tarfile
import zlib

root = Path("vendor/gcc")
out = Path("build/native")
files, links = {}, {}
for line in (root / "SHA256SUMS").read_text().splitlines():
    expected, name = line.split()
    apk = root / name
    if hashlib.sha256(apk.read_bytes()).hexdigest() != expected:
        raise ValueError("GCC package checksum mismatch: " + name)
    with tarfile.open(apk, "r:gz", ignore_zeros=True) as src:
        for m in src:
            if not m.name.startswith(("usr/bin/", "usr/lib/", "usr/libexec/", "usr/include/")):
                continue
            path = "/" + m.name
            if m.isreg():
                files[path] = src.extractfile(m).read()
            elif m.islnk() or m.issym():
                base = posixpath.dirname(path) if m.issym() else "/"
                links[path] = posixpath.normpath(posixpath.join(base, m.linkname))

# Preserve symlinks and hard links without expanding the same binaries twice.
def virtual(path):
    return path[4:] if path.startswith("/usr/bin/") else path

def record(key, n):
    encoded = virtual(key).encode() + b"\0"
    if len(encoded) > 384:
        raise ValueError(key)
    return struct.pack("<II", len(encoded), n) + encoded

payload = bytearray()
for path, data in sorted(files.items()):
    payload.extend(record(path, len(data)))
    payload.extend(data)
aliases = []
for path, target in sorted(links.items()):
    while target in links:
        target = links[target]
    if target in files:
        aliases.append((virtual(path), virtual(target)))

# Dense prefix for boot-area headroom, fast LZ4 for the bulk of GCC.
prefix = min(96 << 20, len(payload)//2)
dense = zlib.compress(payload[:prefix], 7)[2:-4]
(out / "gcc.deflate").write_bytes(dense)
total = len(payload)
del payload[:prefix]
codec = c.CDLL("liblz4.so.1")
src = (c.c_char * len(payload)).from_buffer(payload)
cap = codec.LZ4_compressBound(len(src))
result = c.create_string_buffer(cap)
size = codec.LZ4_compress_HC(src, result, len(src), cap, 11)
if size <= 0:
    raise ValueError("cannot compress GCC image")
(out / "gcc.lz4").write_bytes(result.raw[:size])
(out / "gcc.h").write_text(
    f"#define GCC_BYTES {total}\n#define GCC_PREFIX {prefix}\n"
    "static const char *const gcc_aliases[][2] = {\n" +
    "".join(f'    {{"{a}", "{b}"}},\n' for a,b in aliases) + "};\n")
print("GCC", len(files), "files,", len(aliases), "aliases,", len(src), "->", size)
