"""Assemble the read-only BerlyxOffice workspace for an OB developer boot."""
import hashlib
from pathlib import Path
import struct
import sys

PREFIX = "/usr/src/berlyxoffice/"
EXPECTED = "897be1ccea34038ccd29cd23dfd8ddbee23fa3ef29812c5b1e60f77a22bee1bf"

def pack(root, output):
    paths = sorted(p for p in root.rglob("*") if p.is_file() and
                   not set(p.relative_to(root).parts) & {".git", "target", "dist", "__pycache__"})
    image = bytearray()
    for path in paths:
        if path.is_symlink():
            raise ValueError("unexpected symbolic link")
        name = (PREFIX + path.relative_to(root).as_posix() + "\0").encode()
        body = path.read_bytes()
        image.extend(struct.pack("<II", len(name), len(body)))
        image.extend(name)
        image.extend(body)
    digest = hashlib.sha256(image).hexdigest()
    print(len(paths), len(image), digest)
    if digest != EXPECTED:
        raise ValueError("expected a clean OBports-pkgs 62c5c5b BerlyxOffice tree")
    output.parent.mkdir(exist_ok=True, parents=True)
    output.write_bytes(image)

if __name__ == "__main__":
    pack(Path(sys.argv[1]), Path(sys.argv[2] if len(sys.argv)>2 else "build/rust/OfficeSource.ob"))
