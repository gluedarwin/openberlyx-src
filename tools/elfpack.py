#!/usr/bin/env python3
"""Build a read-only OB executable bundle. Never run or modify input files."""
import argparse
import struct
from pathlib import Path, PurePosixPath

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("files", metavar="/guest/path=local-file", nargs='+')
    args = parser.parse_args()
    paths = {"/bin/busybox", "/bin/obgui", "/lib/ld-musl-x86_64.so.1", "/lib/libc.so", "/bin/obtools", "/etc/passwd", "/etc/group", "/etc/hosts", "/etc/resolv.conf"}
    bundle = bytearray()
    for spec in args.files:
        path, sep, host = spec.partition('=')
        guest = PurePosixPath(path)
        key = path.encode() + b'\0'
        if (not sep or not guest.is_absolute() or '..' in guest.parts or
                str(guest) != path or len(key) > 384 or path in paths):
            parser.error(f"Invalid or duplicate guest path {path}")
        paths.add(path)
        src = Path(host)
        if len(paths) > 53 or len(bundle)+8+len(key)+src.stat().st_size > 5*1024*1024:
            parser.error('Up to 44 files and 5 MiB including headers')
        data = src.read_bytes()
        bundle.extend(struct.pack('<II',len(key),len(data)))
        bundle.extend(key)
        bundle.extend(data)
    with args.output.open('xb') as out:
        out.write(bundle)

if __name__ == '__main__':
    main()
