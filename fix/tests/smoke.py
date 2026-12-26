"""End-to-end HTTP repository, real make builds and hostile cache responses."""

import functools
import http.server
import json
import os
from pathlib import Path
import subprocess
import shutil
import sys
import tarfile
import tempfile
import threading

here = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(here))
import fix


class Server(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_PUT(self):
        p = Path(self.translate_path(self.path))
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(self.rfile.read(int(self.headers["Content-Length"])))
        self.send_response(201)
        self.end_headers()


def cli(*args, fail=None):
    program = (
        [os.environ["FIX_BINARY"]]
        if "FIX_BINARY" in os.environ
        else [sys.executable, "-S", str(here / "fix.py")]
    )
    r = subprocess.run(
        program + list(args),
        cwd=project,
        text=True,
        capture_output=True,
        env=dict(os.environ, FIX_TEST_HOME=str(home), no_proxy="127.0.0.1", NO_PROXY="127.0.0.1"),
    )
    result = r.stdout + r.stderr
    assert not r.returncode if fail is None else r.returncode and fail in result, (
        args,
        r.returncode,
        result,
    )
    return result.strip()


def recipe(name, dep=False):
    rel = "tools/" + name
    d = www / rel
    d.mkdir(parents=True)
    src = root / (name + "-1.2.0")
    src.mkdir()
    if dep:
        (src / "program.c").write_text('#include <stdio.h>\nint main(void) { puts("hello"); }\n')
        (src / "Makefile").write_text(
            "all:\n\tbanner\n\tcc program.c -o greet\ninstall:\n\tmkdir -p $(PREFIX)/bin\n\tcp greet $(PREFIX)/bin/\n"
        )
        (d / "patches").mkdir()
        (d / "patches/patch-aa").write_text(
            '--- a/program.c\n+++ b/program.c\n@@ -1,2 +1,2 @@\n #include <stdio.h>\n-int main(void) { puts("hello"); }\n+int main(void) { puts("patched"); }\n'
        )
        (d / "PLIST").write_text("bin/greet\n")
    else:
        (src / "Makefile").write_text(
            "all:\n\tpython3 -c 'import socket; socket.socket()' 2>/dev/null && exit 1 || true\ninstall:\n\tmkdir -p $(PREFIX)/bin\n\tprintf '#!/bin/sh\\necho banner\\n' > $(PREFIX)/bin/banner\n\tchmod +x $(PREFIX)/bin/banner\n"
        )
    tarball = www / "mirror" / (src.name + ".tar.gz")
    with tarfile.open(tarball, "w:gz") as tf:
        tf.add(src, arcname=src.name)
    raw = tarball.read_bytes()
    (d / "Makefile").write_text(
        "DISTNAME= "
        + src.name
        + "\nCATEGORIES= tools\nCOMMENT= Test "
        + name
        + "\nMASTER_SITES= "
        + base
        + "/absent/ "
        + base
        + "/mirror/\n"
        + ("BUILD_DEPENDS= banner>=1.0:../../tools/banner\n" if dep else "")
    )
    (d / "distinfo").write_text(
        ("SHA256 (" + tarball.name + ") = " + fix.sha(raw) + "\n" if dep else "")
        + "SHA512 ("
        + tarball.name
        + ") = "
        + fix.hashlib.sha512(raw).hexdigest()
        + "\nSize ("
        + tarball.name
        + ") = "
        + str(len(raw))
        + " bytes\n"
    )
    return {
        "path": rel,
        "name": name,
        "version": "1.2.0",
        "files": {
            p.relative_to(d).as_posix(): fix.sha(p.read_bytes()) for p in d.rglob("*") if p.is_file()
        },
    }


def test():
    global home
    seed = bytes.fromhex("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60")
    sig = fix.sign(seed, b"")
    assert (
        sig.hex()
        == "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b"
    )
    assert fix.verify(fix.public(seed), b"", sig) and not fix.verify(fix.public(seed), b"x", sig)
    cli("doctor")
    key = cli("keygen")
    signing = home / "signing.key"
    assert signing.stat().st_mode & 0o777 == 0o600
    name, seed = fix.secret(signing)
    rows = [recipe("banner"), recipe("greet", True)]
    index = www / "INDEX"
    index.write_bytes(fix.canonical(rows))
    signature = www / "fix-repo.sig"
    signature.write_text(
        name + ":" + fix.b64(fix.sign(seed, fix.index_message("main", index.read_bytes())))
    )
    cli("repo", "add", "bad", base, fail="--insecure")
    cli("repo", "add", "main", base, "--key", key)
    cli("repo", "update")
    original = index.read_bytes()
    index.write_bytes(original + b" ")
    cli("repo", "update", "main", fail="invalid index signature")
    index.write_bytes(original)
    assert "greet 1.2.0" in cli("--offline", "search", "greet", "--exact", "--repo", "main")
    cli("init", "greet@^1.2")
    path = www / "mirror/greet-1.2.0.tar.gz"
    good = path.read_bytes()
    path.write_bytes(good[:-1] + bytes([good[-1] ^ 1]))
    cli("fetch", fail="checksum mismatch")
    path.write_bytes(good)
    cli("fetch")
    cli("--offline", "build")
    assert cli("shell", "--", "greet") == "patched"
    lock = json.loads((project / "fix.lock").read_text())
    assert lock["roots"] == {"greet": "^1.2"}
    assert lock["packages"]["greet"]["deps"]["banner"] == lock["packages"]["banner"]["hash"]
    assert seed.hex() not in json.dumps(lock) and key not in json.dumps(lock)
    assert "unchanged" in cli("--offline", "build")
    cli("--offline", "fetch")
    assert "banner" in cli("tree")
    cli("remove", "banner", fail="required by")
    print(
        "PASS signatures, mirror fallback, checksums, offline compile, patch, dependency and lock",
        flush=True,
    )
    if "--mini" in sys.argv:
        return
    cli("cache", "add", "local", base + "/cache")
    cli("push", "greet", "--cache", "local", "--key", str(signing))
    assert not any(
        seed.hex().encode() in p.read_bytes() for p in (www / "cache").rglob("*") if p.is_file()
    )
    home = root / "new"
    cli("cache", "add", "local", base + "/cache")
    cli("pull", fail="untrusted cache entry")
    cli("trust", key)
    h = lock["packages"]["banner"]["hash"]
    archive = www / "cache/nar" / (h + ".tar.gz")
    packed = archive.read_bytes()
    archive.write_bytes(packed + b"x")
    cli("pull", fail="archive size")
    assert not list((home / "store").iterdir())
    archive.write_bytes(packed)
    info = www / "cache" / (h + ".info.json")
    raw = info.read_bytes()
    obj = json.loads(raw)
    obj["listing"][0][1] ^= 1
    info.write_bytes(fix.canonical(obj))
    cli("pull", fail="nar listing mismatch")
    info.write_bytes(raw)
    cli("pull", "greet", "--cache", "local")
    assert cli("shell", "--", "greet") == "patched"
    assert "substituted from local" in cli("status")
    if shutil.which("zstd"):
        cli("push", "--cache", "local", "--key", str(signing), "--compression", "zstd")
        home = root / "zstd"
        cli("cache", "add", "local", base + "/cache")
        cli("trust", key)
        cli("pull")
        assert cli("shell", "--", "greet") == "patched"
        print("PASS zstd cache round trip", flush=True)
    home = root / "compile"
    cli("repo", "add", "main", base + "/INDEX", "--key", key)
    cli("cache", "add", "local", base + "/cache")
    cli("trust", key)
    cli("build", "--no-substitute")
    assert "built" in cli("status")
    cli("install", "banner@main")
    cli("remove", "greet")
    assert "greet" not in cli("list")
    assert "keep" in cli("gc")
    cli("--offline", "rollback")
    assert cli("shell", "--", "greet") == "patched"
    assert "* 2" in cli("generations")
    cli("rollback", "3")
    assert "collect" in cli("gc", "-d", "--dry-run")
    cli("gc", "-d")
    assert len(list((home / "store").iterdir())) == 1
    assert len(cli("generations").splitlines()) == 1
    print(
        "PASS signed push and pull, tampering, untrusted key, forced source, rollback, GC", flush=True
    )
    sample = home / "local/demo"
    sample.mkdir(parents=True)
    (sample / "data").write_text("demo")
    (sample / "fix.yml").write_text("""package:
  name: demo
  version: 1.0.0
source:
  type: local
  dir: .
build:
  steps:
    - 'mkdir -p "$FIX_OUT/share"'
    - 'cp data "%(out)s/share/demo"'
env:
  DEMO: "%(out)s/share/demo"
""")
    cli("install", "demo")
    assert cli("shell", "--", "bash", "-c", 'cat "$DEMO"') == "demo"
    for a, b in [("a", "b"), ("b", "a")]:
        d = home / "local" / a
        d.mkdir()
        (d / "fix.yml").write_text(
            json.dumps({"package": {"name": a, "version": "1"}, "depends": {b: "*"}})
        )
    cli("install", "a", fail="dependency cycle")
    assert fix.matches("1.2.3", ">=1,<2") and not fix.matches("2.0.0", "^1.2")
    cli("install", "greet@^2.0", fail="no candidate")
    print("PASS local YAML and exported environment")
    export = root / "export"
    pkg = export / "tools/tiny"
    pkg.mkdir(parents=True)
    (pkg / "fix.yml").write_text("""package:
  name: tiny
  version: 1.5.1
source:
  type: tarball
build:
  steps:
    - 'echo tiny > "$FIX_OUT/message"'
""")
    with tarfile.open(www / "collection.tar.gz", "w:gz") as t:
        t.add(export, arcname="collection")
    cli("repo", "add", "tar", base + "/collection.tar.gz", "--insecure")
    assert "tiny 1.5.1 tar" in cli("search", "tiny")
    cli("repo", "add", "http", base + "/tools/banner/", "--insecure")
    assert "banner 1.2.0 http" in cli("search", "banner", "--repo", "http")
    if shutil.which("git"):

        def git(*args):
            subprocess.run(["git", "-C", export, *args], check=True, capture_output=True)

        git("init", "-b", "main")
        git("add", "tools")
        git("-c", "user.name=fixture", "-c", "user.email=test@example.org", "commit", "-m", "fixture")
        cli("repo", "add", "git", "git+" + export.as_uri() + "#main:tools/tiny", "--insecure")
        assert "tiny 1.5.1 git" in cli("search", "tiny", "--repo", "git")
    print("PASS archive, direct HTTP tree and repository discovery")


with tempfile.TemporaryDirectory() as temp:
    root = Path(temp).resolve()
    www = root / "www"
    (www / "mirror").mkdir(parents=True)
    project = root / "project"
    project.mkdir()
    home = root / "first"
    with http.server.ThreadingHTTPServer(
        ("127.0.0.1", 0), functools.partial(Server, directory=str(www))
    ) as server:
        base = "http://127.0.0.1:" + str(server.server_port)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            test()
        finally:
            server.shutdown()
