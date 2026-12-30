"""Pack the immutable OB SDK, keeping the boot image below the BIOS limit."""
from pathlib import Path
import hashlib, io, struct, tarfile, zipfile, zlib

base = Path("vendor/sdk")
out = Path("build/native")
images = {}
modules = io.BytesIO()
lib = "/usr/lib/python3.12/"
with zipfile.ZipFile(modules, "w") as py:
    for apk in sorted(base.glob("*.apk")):
        with tarfile.open(apk, "r:gz", ignore_zeros=True) as archive:
            for member in archive:
                if not member.isfile():
                    continue
                name = "/" + member.name
                if not name.startswith("/usr/"):
                    continue
                if name.startswith(lib):
                    rel = name[len(lib):]
                    if rel.endswith(".py") and rel.split("/")[0] not in (
                        "idlelib", "tkinter", "turtledemo", "ensurepip", "lib2to3",
                        "pydoc_data", "venv", "config-3.12-x86_64-linux-musl"):
                        data = archive.extractfile(member).read()
                        if rel == "os.py":
                            images[name] = data
                        py.writestr(zipfile.ZipInfo(rel), data)
                    elif rel.startswith("lib-dynload/") and rel.endswith(".so"):
                        data = archive.extractfile(member).read()
                        if any(x in data for x in (b"libssl.so", b"libcrypto.so", b"libncurses",
                                                    b"libexpat", b"libffi",
                                                    b"libsqlite", b"libreadline", b"libpanel")):
                            continue
                        images[name] = data
                    continue
                if name.startswith("/usr/bin/"):
                    if name.split("/")[-1] not in ("make", "bmake", "python3.12", "tcc",
                            "as", "ld", "ar", "nm", "ranlib", "objcopy", "objdump",
                            "readelf", "size", "strip", "addr2line"):
                        continue
                    name = name[4:].replace("python3.12", "python3")
                elif name.startswith("/usr/lib/libz.so."):
                    name = "/lib/libz.so.1"
                elif name.startswith(("/usr/lib/libzstd.so.", "/usr/lib/libjansson.so.",
                                      "/usr/lib/libctf.so.", "/usr/lib/libctf-nobfd.so.",
                                      "/usr/lib/libsframe.so.")):
                    name = name.rsplit(".", 2)[0]
                elif name.endswith(".a") and apk.name not in ("tcc-static.apk","musl-dev.apk"):
                    continue
                elif not name.startswith(("/usr/lib/", "/usr/include/", "/usr/share/mk/")):
                    continue
                images[name] = archive.extractfile(member).read()
images["/usr/lib/python312.zip"] = modules.getvalue()
for recipe in Path("vendor/pkgsrc").glob("*/*/distinfo"):
    for line in recipe.read_text().splitlines():
        if line.startswith("SHA1 (patch-"):
            leaf, digest = line[6:].split(") = ")
            path = recipe.parent / "patches" / leaf
            if path.is_file():
                body = path.read_bytes().split(b"\n", 1)[1]
                if hashlib.sha1(body).hexdigest() != digest:
                    raise ValueError("patch checksum mismatch: " + leaf)
for p in sorted(Path("vendor/pkgsrc").rglob("*")):
    if p.is_file():
        images["/usr/" + str(p.relative_to("vendor"))] = p.read_bytes()
for p in [Path("fix/native.py"), Path("build/fix"), Path("build/obweb"), Path("build/obtop")]:
    if p.exists():
        images["/usr/lib/fix.py" if p.suffix else "/bin/"+p.name] = p.read_bytes()
images["/bin/fixpkg"] = images["/bin/fix"]
for p in sorted(Path("gui/berlyxoffice").rglob("*.lua")):
    images["/usr/share/" + str(p.relative_to("gui"))] = p.read_bytes()
# One copy of each runtime dependency, shared by installed programs.
ports = Path("vendor/ports")
with zipfile.ZipFile(ports / "payload.zip") as payload:
    for line in (ports / "files.tsv").read_text().splitlines():
        key, package, member, digest = line.split("\t")
        data = payload.read(key)
        if hashlib.sha256(data).hexdigest() != digest or "/"+key in images:
            raise ValueError("invalid or conflicting runtime file: "+key)
        images["/"+key] = data
import json, ssl
additional = Path("vendor/additional")
luma = (additional / "luma.obfix").read_bytes()
pin = (additional / "SHA256SUMS").read_text().split()[0]
assert hashlib.sha256(luma).hexdigest() == pin
images["/usr/lib/fix/luma.obfix"] = luma
images["/usr/lib/fix/luma.sha256"] = pin.encode()
# The IDE alone receives the extra control channel. Bind it to the exact
# executable produced by fixpkg, never to an arbitrary user-writable filename.
doc = json.loads(luma)
bundle = "".join('package.preload["'+key+'"] = function(...)\n'+src+'\nend\n'
                 for key,src in sorted(doc["modules"].items())) + doc["main"]
(out/"luma.h").write_text("static const unsigned char luma_hash[32]={"+
    ",".join(map(str,hashlib.sha256(bundle.encode()).digest()))+"};\n")
roots = (out/"ca.bin").read_bytes()
pem = []
while roots[:2] != b"\0\0":
    n = int.from_bytes(roots[:2],"little")
    pem.append(ssl.DER_cert_to_PEM_cert(roots[2:2+n]))
    roots = roots[2+n:]
images["/etc/ssl/certs/ca-certificates.crt"]="".join(pem).encode()
mpv = Path("vendor/mpv")
for record in (mpv / "SHA256SUMS").read_text().splitlines():
    digest, name = record.split()
    data = (mpv / name).read_bytes()
    assert hashlib.sha256(data).hexdigest() == digest
    images["/usr/lib/" + ("fix/bin/mpv" if name == "mpv" else name)] = data
images["/usr/pkgsrc/mk/platform/OpenBerlyx.mk"] = Path("fix/OpenBerlyx.mk").read_bytes()
images["/usr/lib/fix/ports.tsv"] = (ports / "ports.tsv").read_bytes()
for f in Path("vendor/terminal").rglob("*"):
    if f.is_file():
        images["/"+str(f.relative_to("vendor/terminal"))] = f.read_bytes()
assert len(images) < 960
payload = bytearray()
for path, data in sorted(images.items()):
    key = path.encode() + b"\0"
    assert len(key) <= 384
    payload.extend(struct.pack("<II", len(key), len(data)) + key + data)
for name, src in (("sdk", payload), ("wall", (out / "wall.raw").read_bytes())):
    dst = zlib.compress(src, 9)[2:-4]
    (out / (name + ".deflate")).write_bytes(dst)
    print(name, len(src), "->", len(dst))
(out / "sdk.h").write_text(f"#define SDK_BYTES {len(payload)}\n")
