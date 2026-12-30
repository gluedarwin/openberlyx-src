"""Build the portable source package consumed by the OB guest's fixpkg."""
from pathlib import Path
import hashlib
import json
root=Path(__file__).resolve().parent
src=root/"src"
modules={"luma."+p.stem:p.read_text(encoding="utf-8")
         for p in sorted(src.glob("*.lua")) if p.name!="main.lua"}
widgets=(root/"vendor/ob.lua").read_text()
assert "]====]" not in widgets
modules["luma.widgets"]="return [====["+widgets+"]====]"
package={"format":"ob-lua-1", "name":"luma", "version":"1.0.0",
         "main":(src/"main.lua").read_text(), "modules":modules}
dist=root.parents[1]/"dist"
dist.mkdir(exist_ok=True)
data=(json.dumps(package,ensure_ascii=False,separators=(",",":"))+"\n").encode()
(dist/"luma.obfix").write_bytes(data)
(dist/"SHA256SUMS").write_text(hashlib.sha256(data).hexdigest()+"  luma.obfix\n")
