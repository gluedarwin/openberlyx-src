"""Prepare read-only upstream compiler files. This never builds an application."""
from pathlib import Path
import hashlib
import struct
import subprocess
import sys
import tarfile

target = "x86_64-unknown-linux-musl"
release = "1.101.0"
digests = {
    "cargo": "42f1bbae47129b8e845acdd27b2ddb15199530c3a71cd0e5507927d65d05bf99",
    "rustc": "cdefbf2de00478e8c404877ef90cac6166fca7c3dc309119dea0e62037950736",
    "rust-std": "51845309afbdfe1f5b4139f82c9843ad848ad3f909a54feb7ed5f5d28f60d368",
}

def prepare(root):
    root.mkdir(exist_ok=True, parents=True)
    out = root / "Rust.ob"
    with out.with_suffix(".tmp").open("wb") as f:
        for package, digest in digests.items():
            path = root / (package + ".tar.xz")
            if not path.exists():
                url = f"https://static.rust-lang.org/dist/2026-12-24/{package}-{release}-{target}.tar.xz"
                subprocess.run(["curl","--fail","-L","--retry","3","-o", str(path),url], check=True)
            if hashlib.sha256(path.read_bytes()).hexdigest() != digest:
                raise ValueError("checksum mismatch for "+str(path))
            with tarfile.open(path, "r|xz") as archive:
                for m in archive:
                    if not m.isfile():
                        continue
                    parts = m.name.split("/", 2)
                    if len(parts) != 3:
                        continue
                    name = parts[2]
                    if name not in ("bin/cargo", "bin/rustc") and not name.startswith(
                            ("lib/librustc_driver-", "lib/rustlib/"+target+"/lib/")):
                        continue
                    data = archive.extractfile(m).read()
                    key = ("/"+name+"\0").encode()
                    f.write(struct.pack("<II",len(key),len(data)))
                    f.write(key)
                    f.write(data)
                    if len(data)>10000000 or name.startswith("bin/"):
                        print(name,len(data),flush=True)
        if f.tell() > 640 << 20:
            raise ValueError("SDK exceeds reserved memory")
    out.with_suffix(".tmp").replace(out)
    digest = hashlib.sha256(out.read_bytes()).hexdigest()
    if digest != "3ccf53685f7001a5b715908848198d0d0b97bf63067f696bf67033c5bd3906de":
        raise ValueError("compiler image does not match the OB boot manifest")
    print(out, out.stat().st_size, digest)

if __name__ == "__main__":
    prepare(Path(sys.argv[1] if len(sys.argv)>1 else "build/rust"))
