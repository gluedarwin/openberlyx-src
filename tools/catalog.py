"""Create a browse-only index from a local NetBSD pkg_summary.gz.
Source recipes and dependencies are read from pkgsrc at build time.
"""
import gzip
import re
import sys
from pathlib import Path

paths = {}
for packet in gzip.open(sys.argv[1], "rt", encoding="utf-8", errors="replace").read().split("\n\n"):
    values = dict(s.split("=",1) for s in packet.splitlines() if "=" in s)
    path = values.get("PKGPATH","")
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9+_.-]*/[A-Za-z0-9][A-Za-z0-9+_.-]*",path):
        continue
    desc = " ".join(values.get("COMMENT","").encode("ascii","ignore").decode().split())
    if len(path)<=72 and len(path.split("/")[1])<56:
        paths[path]=desc[:100]
if len(paths)<1000:
    raise SystemExit("unexpectedly small pkg_summary")
target = Path("vendor/pkgsrc/catalog.tsv")
target.write_text("".join(k+"\t"+paths[k]+"\n" for k in sorted(paths,key=str.lower)))
print(len(paths),"package paths")
