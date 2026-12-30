"""Use OpenBerlyx's executable deflate format to fit the boot partition."""
import sys
import zlib
from pathlib import Path

source, target = map(Path, sys.argv[1:])
for name in ("git", "git-remote-http"):
    data = (source/name).read_bytes()
    assert len(data) <= 4 * 1024**2 and data.startswith(b"\x7fELF")
    (target/name).write_bytes(b"OBZ1" + len(data).to_bytes(4, "little") + zlib.compress(data, 9)[2:-4])
