#!/usr/bin/env python3
"""Write the read-only OB_ELF import with the pinned package recipe."""

import struct
import sys
from pathlib import Path


def bundle(recipe):
    path = b"/install.py\0"
    if not 0 < len(recipe) < 32768:
        raise ValueError("invalid installer length")
    return struct.pack("<II", len(path), len(recipe)) + path + recipe


if __name__ == "__main__":
    Path(sys.argv[2]).write_bytes(bundle(Path(sys.argv[1]).read_bytes()))
