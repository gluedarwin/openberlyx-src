#!/usr/bin/env python3
"""fix - per-user source packages and signed substitutes. BSD-3-Clause."""

import argparse
import ast
import base64
import ctypes
import datetime
import errno
import fcntl
import functools
import fnmatch
import hashlib
import io
import json
import os
from pathlib import Path, PurePosixPath
import platform
import re
import secrets
import shutil
import stat
import struct
import subprocess
import sys
import tarfile
import tempfile
import time
from urllib.error import HTTPError, URLError
from urllib.parse import urljoin, urlsplit
from urllib.request import Request, urlopen

VERSION = "1.0"
ROOT = Path(os.environ.get("FIX_TEST_HOME") or Path.home() / ".fix").absolute()
STORE = ROOT / "store"
CONFIG = ROOT / "config.yml"
REPOS = ROOT / "repos"
GEN = ROOT / "generations"
DIST = ROOT / "distfiles"
META = ".fix-meta.json"


class Error(Exception):
    pass


def need(ok, message):
    if not ok:
        raise Error(message)


def say(*args):
    if not opt.q:
        print(*args, flush=True)


def trace(*args):
    if opt.v:
        say(*args)


def identifier(s):
    need(
        isinstance(s, str) and re.fullmatch(r"[A-Za-z0-9_+][A-Za-z0-9_.+-]*", s), f"invalid name {s!r}"
    )
    return s


def relative(s):
    p = PurePosixPath(s)
    need(not p.is_absolute() and ".." not in p.parts and "\0" not in s, f"unsafe path {s!r}")
    return str(p)


def items(s):
    if s is None:
        return []
    return s if isinstance(s, list) else [s]


def canonical(d):
    return json.dumps(d, sort_keys=True, separators=(",", ":"), ensure_ascii=False).encode()


def sha(b):
    return hashlib.sha256(b).hexdigest()


def digest(d):
    return sha(canonical(d))


def atomic(p, data, mode=0o600):
    p.parent.mkdir(parents=True, exist_ok=True)
    if not isinstance(data, bytes):
        data = (json.dumps(data, ensure_ascii=False, indent=2) + "\n").encode()
    with tempfile.NamedTemporaryFile(dir=p.parent, delete=False) as f:
        tmp = Path(f.name)
        try:
            f.write(data)
            f.flush()
            os.fchmod(f.fileno(), mode)
            os.replace(tmp, p)
        finally:
            tmp.unlink(missing_ok=True)


def read(p, default=None):
    if not p.is_file():
        return default if default is not None else {}
    return yaml(p.read_text())


# Small YAML subset. JSON is valid YAML and is used for machine-written mappings.
def splitflow(s, sep):
    quote = None
    start = depth = 0
    for i, ch in enumerate(s):
        if quote:
            if ch == quote and s[i - 1] != "\\":
                quote = None
        elif ch in "'\"":
            quote = ch
        elif ch in "[{":
            depth += 1
        elif ch in "]}":
            depth -= 1
        elif ch == sep and not depth:
            yield s[start:i].strip()
            start = i + 1
    yield s[start:].strip()


def scalar(v):
    if not v:
        return ""
    if v[0] in "\"'" and v[-1] == v[0]:
        return ast.literal_eval(v)
    if v[0] == "[" and v[-1] == "]":
        return [scalar(x) for x in splitflow(v[1:-1], ",") if x]
    if v[0] == "{" and v[-1] == "}":
        return {
            str(scalar(k.strip())): scalar(val.strip())
            for k, val in (a.split(":", 1) for a in splitflow(v[1:-1], ",") if a)
        }
    if v in ("null", "~"):
        return None
    if v in ("true", "false"):
        return v == "true"
    if v.isdigit() and len(v) < 16:
        return int(v)
    return v


def yaml(text):
    try:
        return json.loads(text)
    except ValueError:
        pass
    lines = []
    for raw in text.splitlines():
        if not raw.strip() or raw.strip() == "---":
            continue
        indent = len(raw) - len(raw.lstrip())
        s = raw.strip()
        if s.startswith("#"):
            continue
        # A comment starts only after whitespace outside a quoted value.
        q = None
        for j, c in enumerate(s):
            if q:
                if q == c and s[j - 1] != "\\":
                    q = None
            elif c in "\"'" and (j == 0 or s[j - 1].isspace()):
                q = c
            elif c == "#" and j and s[j - 1].isspace():
                s = s[:j].rstrip()
                break
        if re.match(r"^- [\w.+-]+:(?:\s|$)", s):
            lines.append((indent, "-"))
            indent += 2
            s = s[2:]
        lines.append((indent, s))

    def parse(i, level):
        seq = lines[i][1] == "-" or lines[i][1].startswith("- ")
        d = [] if seq else {}
        while i < len(lines) and lines[i][0] == level:
            s = lines[i][1]
            i += 1
            if seq:
                need(s == "-" or s.startswith("- "), f"expected list item near {s}")
                v = s[1:].strip()
            else:
                k, sep, v = s.partition(":")
                k = str(scalar(k.strip()))
                need(sep and k not in d, f"invalid or duplicate mapping key {k}")
                v = v.strip()
            if v in ("|", ">"):
                block = []
                while i < len(lines) and lines[i][0] > level:
                    block.append(lines[i][1])
                    i += 1
                val = ("\n" if v == "|" else " ").join(block)
            elif not v and i < len(lines) and lines[i][0] > level:
                val, i = parse(i, lines[i][0])
            else:
                val = scalar(v) if v else {}
            if seq:
                d.append(val)
            else:
                d[k] = val
        return d, i

    if not lines:
        return {}
    result, n = parse(0, lines[0][0])
    need(n == len(lines), "unsupported YAML indentation")
    return result


# RFC 8032 Ed25519, extended Edwards coordinates. Python integers are variable time.
P = 2**255 - 19
L = 2**252 + 27742317777372353535851937790883648493
D = -121665 * pow(121666, -1, P) % P
IDENTITY = (0, 1, 1, 0)


def le(x):
    return x.to_bytes(32, "little")


def num(b):
    return int.from_bytes(b, "little")


def h512(b):
    return hashlib.sha512(b).digest()


def decodepoint(b):
    need(len(b) == 32, "invalid Ed25519 point length")
    y = num(b) & ((1 << 255) - 1)
    sign = b[31] >> 7
    need(y < P, "non-canonical Ed25519 point")
    x2 = (y * y - 1) * pow(1 + D * y * y, -1, P) % P
    x = pow(x2, (P + 3) // 8, P)
    if x * x % P != x2:
        x = x * pow(2, (P - 1) // 4, P) % P
    need(x * x % P == x2 and (x or not sign), "invalid Ed25519 point")
    if x & 1 != sign:
        x = P - x
    return x, y, 1, x * y % P


B = decodepoint(le(4 * pow(5, -1, P) % P))


def pointadd(a, b):
    x, y, z, t = a
    X, Y, Z, T = b
    u = (y - x) * (Y - X) % P
    v = (y + x) * (Y + X) % P
    w = 2 * D * t * T % P
    k = 2 * z * Z % P
    return ((v - u) * (k - w) % P, (k + w) * (v + u) % P, (k - w) * (k + w) % P, (v - u) * (v + u) % P)


def mul(p, n):
    r = IDENTITY
    while n:
        if n & 1:
            r = pointadd(r, p)
        n >>= 1
        p = pointadd(p, p)
    return r


def encodepoint(p):
    x, y, z, _ = p
    inv = pow(z, -1, P)
    return le((y * inv % P) | ((x * inv % P & 1) << 255))


def expand(seed):
    need(len(seed) == 32, "invalid signing seed")
    h = h512(seed)
    return ((num(h[:32]) & ((1 << 254) - 8)) | (1 << 254)), h[32:]


def public(seed):
    return encodepoint(mul(B, expand(seed)[0]))


def sign(seed, msg):
    a, prefix = expand(seed)
    r = num(h512(prefix + msg)) % L
    R = encodepoint(mul(B, r))
    k = num(h512(R + public(seed) + msg)) % L
    return R + le((r + k * a) % L)


def verify(pk, msg, sig):
    try:
        if len(sig) != 64 or num(sig[32:]) >= L or pk == le(1):
            return False
        a = decodepoint(pk)
        r = decodepoint(sig[:32])
        if encodepoint(mul(a, L)) != le(1):
            return False
        k = num(h512(sig[:32] + pk + msg)) % L
        return encodepoint(mul(B, num(sig[32:]))) == encodepoint(pointadd(r, mul(a, k)))
    except (Error, ValueError):
        return False


def b64(data):
    return base64.b64encode(data).decode("ascii")


def keypair(s, size=32):
    n, b = s.strip().split(":", 1)
    raw = base64.b64decode(b, validate=True)
    need(len(raw) == size, "wrong key or signature length")
    return identifier(n), raw


def secret(path):
    p = Path(path).expanduser()
    need(
        p.is_file() and not p.is_symlink() and not p.stat().st_mode & 0o077,
        "signing key must be private (0600)",
    )
    tag, n, s = p.read_text().split()
    need(tag == "fix-key-1" and len(s) == 64, "invalid secret key file")
    return identifier(n), bytes.fromhex(s)


def signed(keys, sigs, msg):
    trusted = dict(keypair(k) for k in keys)
    for s in items(sigs):
        try:
            name, b = keypair(s, 64)
        except (Error, ValueError):
            continue
        if name in trusted and verify(trusted[name], msg, b):
            return True
    return False


def index_message(name, data):
    return ("fix-repo-1;" + sha(data) + ";" + name).encode()


# Repository transport. Verify a complete snapshot before changing the local index.
def url(s):
    if urlsplit(s).scheme:
        return s
    return Path(s).expanduser().absolute().as_uri()


def join(base, path):
    return urljoin(base.rstrip("/") + "/", relative(path))


def request(u, data=None, missing=False):
    part = urlsplit(u)
    need(part.scheme in ("http", "https", "file"), "expected an HTTP(S) or file URL")
    if part.scheme == "file":
        from urllib.request import url2pathname

        need(not part.netloc, "nonlocal file URL")
        p = Path(url2pathname(part.path))
        if data is not None:
            atomic(p, data, 0o644)
            return
        if missing and not p.is_file():
            return None
        return p.read_bytes()
    need(not opt.offline, "offline, missing " + part.path)
    for attempt in range(3):
        try:
            trace("PUT" if data is not None else "GET", part.hostname, part.path)
            with urlopen(
                Request(u, data=data, method="GET" if data is None else "PUT"), timeout=25
            ) as r:
                return r.read()
        except HTTPError as e:
            if e.code == 404 and missing:
                return None
            if e.code < 500 and e.code != 429:
                raise
        except (URLError, TimeoutError, ConnectionError):
            pass
        time.sleep(0.15 * (attempt + 1))
    raise Error("transfer failed for " + part.path)


def unpack(raw, dest):
    """Build directories and files first. Never write through an archive link."""
    links = []
    modes = []
    seen = set()
    with tarfile.open(fileobj=io.BytesIO(raw), mode="r:*") as tar:
        for m in tar:
            rel = relative(m.name)
            if rel == ".":
                continue
            need(
                rel not in seen and not m.mode & 0o6000, "duplicate or privileged archive member " + rel
            )
            seen.add(rel)
            p = dest / rel
            need(
                not p.is_symlink() and dest.resolve() in p.resolve().parents,
                "unsafe archive member " + rel,
            )
            p.parent.mkdir(parents=True, exist_ok=True)
            if m.isdir():
                p.mkdir(exist_ok=True)
                modes.append((p, m.mode))
            elif m.isfile():
                with p.open("xb") as out:
                    shutil.copyfileobj(tar.extractfile(m), out)
                p.chmod(m.mode & 0o777)
            elif m.issym() or m.islnk():
                links.append((p, m))
            else:
                raise Error("unsupported archive member " + rel)
    for p, m in links:
        target = p.parent / m.linkname if m.issym() else dest / relative(m.linkname)
        need(
            not os.path.isabs(m.linkname) and dest.resolve() in target.resolve().parents,
            "unsafe link " + m.name,
        )
        if m.issym():
            p.symlink_to(m.linkname)
        else:
            os.link(target, p)
    for p, mode in reversed(modes):
        p.chmod(mode & 0o777)


def tree_root(p):
    children = list(p.iterdir())
    return (
        children[0]
        if len(children) == 1 and children[0].is_dir() and not children[0].is_symlink()
        else p
    )


def clone(u, dest, ref=None, sparse=None):
    need(not opt.offline, "offline, no cached git checkout")
    need(urlsplit(u).scheme in ("http", "https", "git", "file", "ssh"), "unsupported git URL")
    subprocess.run(
        ["git", "clone", "--depth=1"]
        + (["--branch", ref] if ref else [])
        + (["--filter=blob:none", "--sparse"] if sparse else [])
        + ["--", u, str(dest)],
        check=True,
    )
    if sparse:
        subprocess.run(
            ["git", "-C", str(dest), "sparse-checkout", "set", "--", relative(sparse)], check=True
        )


def parse_index(raw):
    text = raw.decode()
    if text.lstrip().startswith(("{", "[", "packages:")):
        data = yaml(text)
        if isinstance(data, dict):
            data = data.get("packages", data)
        if isinstance(data, dict):
            return [
                dict(r, name=k) if isinstance(r, dict) else {"name": k, "path": r}
                for k, r in data.items()
            ]
        return data
    rows = []
    for line in text.splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        fields = line.split("|") if "|" in line else line.split()
        if fields[0].lower() == "name":
            continue
        if len(fields) >= 2 and "/" in fields[1]:
            nv = fields[0].rsplit("-", 1)
            rows.append({"name": nv[0], "version": nv[-1], "path": "/".join(fields[1].split("/")[-2:])})
        elif len(fields) >= 3:
            row = dict(zip(("name", "version", "path"), fields))
            if len(fields) >= 5:
                row["distfiles"] = [
                    dict(name=n, sha256=h) for n, h in zip(fields[3].split(","), fields[4].split(","))
                ]
            rows.append(row)
        else:
            rows.append({"path": fields[0]})
    return rows


def refresh(repo):
    name = identifier(repo["name"])
    u = repo["url"]
    key = repo.get("key")
    need(key or repo.get("insecure"), "repo needs --key NAME:BASE64 or explicit --insecure")
    with tempfile.TemporaryDirectory(dir=REPOS) as tmp:
        work = Path(tmp)
        source = None
        if u.split("#")[0].endswith(".git") or u.startswith(("git+", "git://", "ssh://")):
            source = work / "git"
            remote, _, fragment = u.partition("#")
            branch, _, sparse = fragment.partition(":")
            clone(remote[4:] if remote.startswith("git+") else remote, source, branch or None, sparse)
        elif re.search(r"\.(tgz|tar|tar\.(?:gz|xz|bz2))$", urlsplit(u).path):
            t = work / "tar"
            t.mkdir()
            unpack(request(u), t)
            source = tree_root(t)
        base = source.as_uri() if source else u
        if (
            not source
            and not u.endswith("/")
            and (Path(urlsplit(u).path).suffix or u.lower().endswith("index"))
            and not (u.startswith("file:") and Path(urlsplit(u).path).is_dir())
        ):
            raw = request(u)
            base = u.rsplit("/", 1)[0]
        else:
            raw = None
            for fn in ("INDEX", "fix-repo.json", "index.json", "INDEX.json", "index"):
                raw = request(join(base, fn), missing=True)
                if raw is not None:
                    break
        if raw is None and not key and source:
            paths = {str(f.parent.relative_to(source)) for f in source.rglob("fix.yml")}
            paths.update(str(f.parent.relative_to(source)) for f in source.rglob("distinfo"))
            raw = canonical([{"path": p} for p in sorted(paths)])
        if raw is None and not key and not source:
            # A bare HTTP export may expose an individual port or a BSD SUBDIR tree.
            tree = request(join(base, "Makefile"), missing=True)

            def subdirs(body):
                return re.findall(r"(?m)^\s*SUBDIR\s*\+?=\s*([\w.+-]+)", body.decode())

            paths = []
            if tree and subdirs(tree):
                for category in subdirs(tree):
                    child = request(join(base, category + "/Makefile"), missing=True)
                    if child:
                        leaves = subdirs(child)
                        paths.extend([category + "/" + n for n in leaves] or [category])
            elif tree or request(join(base, "fix.yml"), missing=True):
                paths = ["."]
            if paths:
                raw = canonical([{"path": p} for p in paths])
        need(raw is not None, f"{name}: no repository index")
        if key:
            sig = request(join(base, "fix-repo.sig")).decode().splitlines()
            need(signed([key], sig, index_message(name, raw)), f"{name}: invalid index signature")
        rows = []
        for row in parse_index(raw):
            if isinstance(row, str):
                row = {"path": row}
            sub = relative(row.get("path", row.get("name", ".")))
            if sub.endswith(("/fix.yml", "/Makefile")):
                sub = str(PurePosixPath(sub).parent)
            prefix = join(base, sub)

            def asset(fn, optional=False):
                value = request(join(prefix, fn), missing=optional)
                if value is None:
                    return None
                hashes = row.get("files", {})
                h = hashes.get(fn) or row.get(fn.lower().replace(".", "_") + "_sha256")
                if fn == "fix.yml":
                    h = h or row.get("sha256")
                if h or key:
                    need(h == sha(value), f"{name}/{sub}/{fn}: unsigned or mismatched recipe content")
                return value

            if "recipe" in row or "package" in row:
                spec = row.get("recipe", row)
                if isinstance(spec, str):
                    spec = yaml(spec)
            else:
                doc = asset("fix.yml", True)
                if doc is not None:
                    spec = yaml(doc.decode())
                else:
                    make = asset("Makefile").decode()
                    info = asset("distinfo").decode()
                    plist = asset("pkg-plist", True) or asset("PLIST", True)
                    spec = pkgsrc(make, info, plist.decode() if plist else "")
            spec = {k: v for k, v in spec.items() if not k.startswith("_")}
            pkg = spec["package"]
            for k in ("name", "version"):
                if k in row:
                    need(str(row[k]) == str(pkg[k]), f"{name}: {k} disagrees with index")
            src = spec.setdefault("source", {})
            if row.get("distfiles"):
                actual = {d["name"]: d for d in src["distfiles"]}
                for d in row["distfiles"]:
                    need(
                        all(actual[d["name"]].get(k) == v for k, v in d.items()),
                        f"{name}: index checksum mismatch",
                    )
            # Store patches inside the authenticated snapshot for offline evaluation.
            patches = src.get("patches", [])
            directory = src.pop("patchdir", None)
            if directory:
                paths = [f for f in row.get("files", {}) if f.startswith(directory + "/patch-")]
                if source and not key:
                    paths = [
                        str(p.relative_to(source / sub))
                        for p in (source / sub / directory).glob("patch-*")
                    ]
                patches = sorted(paths or patches)
            spec["_patches"] = [b64(asset(relative(f))) for f in patches]
            need(src.get("type") != "local", "remote recipes cannot read local directories")
            sites = src.get("master_sites", [])
            if not source:
                src["master_sites"] = [urljoin(prefix + "/", x) for x in items(sites)]
            else:
                need(
                    all(urlsplit(site).scheme for site in items(sites)),
                    "use absolute mirrors in archived or git repositories",
                )
            rows.append(spec)
        need(rows, f"{name}: empty repository")
        atomic(REPOS / name / "index.json", rows)
        say(name, len(rows), "packages")


# Common BSD make assignments and distinfo, without evaluating make code.
def pkgsrc(make, info, plist=""):
    var = {}
    for line in re.sub(r"\\\n\s*", " ", make).splitlines():
        m = re.match(r"^\s*([\w.]+)\s*([?:+]?=)\s*(.*?)\s*(?:#.*)?$", line)
        if m:
            k, op, v = m.groups()
            if op == "?=" and k in var:
                continue
            var[k] = (var.get(k, "") + " " + v).strip() if op == "+=" else v

    def expand(s):
        for _ in range(16):

            def repl(m):
                k, _, mod = m.group(1).partition(":")
                if k == "PREFIX":
                    return "%(out)s"
                if k in ("WRKDIR", "WRKSRC"):
                    return "."
                if k == "MASTER_SITE_GITHUB":
                    return "https://github.com/" + mod.lstrip("=")
                if k == "MASTER_SITE_GNU":
                    return "https://ftp.gnu.org/gnu/" + mod.lstrip("=")
                if k == "MASTER_SITE_SOURCEFORGE":
                    return "https://downloads.sourceforge.net/" + mod.lstrip("=")
                need(k in var, "unsupported make variable " + k)
                return var[k].lower() if mod == "tl" else var[k]

            t = re.sub(r"\$\{([^}]+)\}", repl, s)
            if s == t:
                return t
            s = t
        raise Error("cyclic make variable")

    def get(k, d=""):
        return expand(var.get(k, d))

    dist = get(
        "DISTNAME", var.get("PORTNAME", "") + "-" + var.get("PORTVERSION", var.get("DISTVERSION", ""))
    )
    var.setdefault("DISTNAME", dist)
    name, version = get("PKGNAME", dist).rsplit("-", 1)

    def deps(k):
        result = {}
        for item in get(k).split():
            req, _, path = item.partition(":")
            m = re.match(r"([\w.+-]+?)([<>=].*|-[0-9].*|$)", req)
            if m:
                tail = m[2]
                result[m[1]] = tail if tail and not tail.startswith("-") else "*"
            elif path:
                result[path.split("/")[-1]] = "*"
        return result

    sums = {}
    for alg, fn, value in re.findall(r"(?im)^(\w+)\s*\(([^)]+)\)\s*=\s*(\S+)", info):
        alg = alg.lower()
        if alg in ("size", "sha1", "sha256", "sha512", "blake2s"):
            sums.setdefault(fn, {"name": fn})[alg] = int(value) if alg == "size" else value.lower()
    files = get("DISTFILES", dist + get("EXTRACT_SUFX", ".tar.gz")).split()
    need(all(f in sums for f in files), f"missing distinfo for {dist}")
    var.setdefault(".CURDIR", ".")
    var.setdefault("PKGDIR", ".")
    patchdir = relative(get("PATCHDIR", "patches"))
    patchlist = [patchdir + "/" + p for p in sums if p.startswith("patch-")]
    steps = []
    for tag in get("SUBST_CLASSES").split():
        import shlex

        args = get("SUBST_SED." + tag)
        for key in get("SUBST_VARS." + tag).split():
            args += " -e " + shlex.quote("s|@" + key + "@|" + expand("\x24{" + key + "}") + "|g")
        if args:
            steps.append(
                "sed -i "
                + args
                + " "
                + " ".join(shlex.quote(relative(f)) for f in get("SUBST_FILES." + tag).split())
            )
    mandirs = set(re.findall(r"(?m)^(man/man[0-9a-z]+)/", plist))
    man = next(iter(mandirs)) if len(mandirs) == 1 else "man"
    steps += [
        'export BSD_INSTALL_DATA_DIR="install -d -m 755" BSD_INSTALL_DATA="install -m 644" '
        'BSD_INSTALL_PROGRAM="install -m 755" BSD_INSTALL_SCRIPT="install -m 755" '
        'MANDIR="$FIX_OUT/' + man + '"',
        'if [ -x ./configure ]; then ./configure --prefix="$FIX_OUT"; fi',
        'make -j%(jobs)s PREFIX="$FIX_OUT"',
        'make install PREFIX="$FIX_OUT"',
    ]
    return {
        "package": {
            "name": name,
            "version": version,
            "description": get("COMMENT"),
            "categories": get("CATEGORIES").split(),
            "homepage": get("HOMEPAGE"),
        },
        "depends": deps("DEPENDS"),
        "build_depends": deps("BUILD_DEPENDS"),
        "source": {
            "type": "ports" if plist else "pkgsrc",
            "master_sites": get("MASTER_SITES").split(),
            "distfiles": [sums[f] for f in files],
            "patchdir": patchdir,
            "patches": patchlist,
            "wrksrc": get("WRKSRC", ""),
        },
        "build": {
            "steps": steps,
            "plist": [x.strip() for x in plist.splitlines() if x and not x.startswith(("@", "#"))],
        },
    }


# Resolution and content-addressed inputs.
def version(v):
    return tuple(
        (0, int(s)) if s.isdigit() else (1, s.lower()) for s in re.findall(r"\d+|[A-Za-z]+", str(v))
    )


def matches(v, expr):
    for part in str(expr or "*").split(","):
        part = part.strip()
        if part in ("", "*"):
            continue
        a = version(v)
        op, value = re.fullmatch(r"(\^|>=|<=|==|=|<|>)?(.+)", part).groups()
        b = version(value)
        if op == "^":
            nums = [int(x) for x in value.split(".")]
            i = next((j for j, x in enumerate(nums) if x), len(nums) - 1)
            nums[i] += 1
            if not b <= a < version(".".join(map(str, nums[: i + 1]))):
                return False
        elif not {
            ">=": a >= b,
            "<=": a <= b,
            ">": a > b,
            "<": a < b,
            "=": a == b,
            "==": a == b,
            None: a == b,
        }[op]:
            return False
    return True


def requests_for(pkgs):
    if isinstance(pkgs, dict):
        return dict(pkgs)
    result = {}
    for token in items(pkgs):
        name, _, pin = token.partition("@")
        result[identifier(name)] = pin or "*"
    return result


def selector(spec):
    if isinstance(spec, dict):
        return spec.get("repo"), str(spec.get("version", "*"))
    x = str(spec)
    if x and x[0].isalpha():
        return x, "*"
    return None, x


def registry():
    names = [r["name"] for r in config.get("repos", [])]
    preferred = [x["name"] if isinstance(x, dict) else x for x in project.get("repos", [])]
    result = {}

    def add(spec, repo, path=None):
        p = spec["package"]
        p["name"] = identifier(p["name"])
        p["version"] = identifier(str(p["version"]))
        spec["_repo"] = repo
        if path:
            spec["_dir"] = str(path)
        result.setdefault(p["name"], []).append(spec)

    for name in dict.fromkeys(preferred + names):
        need(name in names, "unknown repository " + name)
        for spec in read(REPOS / identifier(name) / "index.json", []):
            add(spec, name)
    for path in sorted((ROOT / "local").glob("*/fix.yml")):
        add(read(path), "local", path.parent)
    if "package" in project:
        add(dict(project), "project", manifest.parent)
    return result


def resolve(roots):
    available = registry()
    result = {}
    visiting = []

    def visit(name, req):
        identifier(name)
        repo, constraint = selector(req)
        if name in visiting:
            raise Error("dependency cycle: " + " -> ".join(visiting + [name]))

        def accepts(s):
            return (not repo or s["_repo"] == repo) and matches(s["package"]["version"], constraint)

        if name in result:
            need(accepts(result[name]), "conflicting requirements for " + name)
            return
        spec = next((s for s in available.get(name, []) if accepts(s)), None)
        need(spec, f"no candidate for {name}@{req}")
        visiting.append(name)
        deps = {}
        for k in ("depends", "build_depends"):
            for dep, pin in requests_for(spec.get(k, {})).items():
                visit(dep, pin)
                deps[dep] = True
        visiting.pop()
        spec["_deps"] = sorted(deps)
        result[name] = spec

    for n, pin in roots.items():
        visit(n, pin)
    return result


def snapshot(base, exclude=(), skipmeta=False):
    records = []

    def walk(d):
        for p in sorted(d.iterdir()):
            name = p.relative_to(base).as_posix()
            if (skipmeta and name == META) or any(fnmatch.fnmatch(name, x) for x in exclude):
                continue
            st = p.lstat()
            r = [name, stat.S_IMODE(st.st_mode)]
            need(not r[1] & 0o6000, "privileged file " + name)
            if p.is_symlink():
                dest = os.readlink(p)
                need(
                    not os.path.isabs(dest) and base.resolve() in p.resolve().parents,
                    "external symlink " + name,
                )
                r += ["l", len(os.fsencode(dest)), dest]
            elif p.is_dir():
                r += ["d", 0]
            elif p.is_file():
                r += ["f", st.st_size, sha(p.read_bytes())]
            else:
                raise Error("unsupported file " + name)
            records.append(r)
            if r[2] == "d":
                walk(p)

    walk(base)
    return sorted(records)


def copy_snapshot(src, dst, records):
    for name, mode, k, *rest in records:
        p = dst / name
        p.parent.mkdir(parents=True, exist_ok=True)
        if k == "d":
            p.mkdir(exist_ok=True)
        elif k == "l":
            p.symlink_to(rest[-1])
        else:
            shutil.copyfile(src / name, p)
        if k != "l":
            p.chmod(mode)
    need(snapshot(dst) == records, "source changed during staging")


def checked(raw, info, label):
    need(len(raw) == int(info["size"]), label + ": size mismatch")
    found = False
    for alg in ("sha256", "sha512", "blake2s", "sha1"):
        if alg not in info:
            continue
        need(hashlib.new(alg, raw).hexdigest() == str(info[alg]).lower(), label + ": checksum mismatch")
        found = True
    need(found, label + ": missing checksum")
    return sha(raw)


def distfile(s, d):
    name = relative(d["name"])
    label = s["_repo"] + "/" + name
    alg = next((a for a in ("sha256", "sha512", "blake2s", "sha1") if a in d), None)
    need(alg and "size" in d, label + ": missing size or checksum")
    hexd = str(d[alg]).lower()
    need(
        re.fullmatch("[0-9a-f]+", hexd) and len(hexd) == hashlib.new(alg).digest_size * 2,
        "invalid checksum",
    )
    path = DIST / (alg + "-" + hexd)
    if path.is_file():
        return checked(path.read_bytes(), d, label)
    for a in ("sha512", "blake2s", "sha1"):
        if a in d and re.fullmatch("[a-f0-9]+", str(d[a])):
            alternate = DIST / (a + "-" + str(d[a]))
            if alternate.is_file():
                raw = alternate.read_bytes()
                h = checked(raw, d, label)
                atomic(path, raw)
                return h
    sources = items(d.get("url")) + [join(url(x), name) for x in items(s["source"].get("master_sites"))]
    sources.extend(join(url(x), name) for x in config.get("distfile-mirrors", []))
    if any(u.startswith("ftp://") for u in sources):
        # Legacy pkgsrc recipes often still specify FTP-only sites.
        sources = [u if not u.startswith("ftp://") else "https://" + u[6:] for u in sources]
        sources.extend(
            [
                join("https://cdn.netbsd.org/pub/pkgsrc/distfiles/", name),
                join("https://distfiles.macports.org/" + identifier(s["package"]["name"]), name),
            ]
        )
    errors = []
    for u in sources:
        try:
            raw = request(u)
            h = checked(raw, d, label)
            atomic(path, raw)
            return h
        except (OSError, Error) as e:
            errors.append(str(e))
    raise Error(f"{label}: " + (", ".join(errors) or "no mirrors"))


def inputs(s, fetch=False):
    src = s.get("source", {})
    base = Path(s.get("_dir", "."))
    patches = []
    if "_patches" in s:
        patches = [base64.b64decode(p, validate=True) for p in s["_patches"]]
    else:
        for patch in items(src.get("patches")):
            p = base / relative(patch)
            need(base.resolve() in p.resolve().parents, "patch outside recipe")
            patches.append(p.read_bytes())
    s["_patchdata"] = patches
    records = []
    if src.get("type") in ("local", "git"):
        if src["type"] == "local":
            need("_dir" in s, "local directory only allowed in local recipes")
            origin = (base / src.get("dir", ".")).resolve()
            need(origin != ROOT and origin not in ROOT.parents, "source contains FIX_TEST_HOME")
        else:
            ref = src.get("ref")
            origin = DIST / ("git-" + digest([src["url"], ref, src.get("commit")]))
            if not origin.exists():
                with tempfile.TemporaryDirectory(dir=DIST) as td:
                    checkout = Path(td) / "source"
                    clone(src["url"], checkout, ref)
                    if src.get("commit"):
                        actual = (
                            subprocess.check_output(["git", "-C", str(checkout), "rev-parse", "HEAD"])
                            .decode()
                            .strip()
                        )
                        need(actual == src["commit"], "git commit mismatch")
                    checkout.rename(origin)
        records = snapshot(origin, [".git", "fix.lock", "fix.yml"] + items(src.get("exclude")))
        s["_origin"] = origin
    s["_records"] = records
    files = []
    for d in src.get("distfiles", []):
        name = relative(d["name"])
        if fetch or "sha256" not in d:
            h = distfile(s, d)
        else:
            h = str(d["sha256"]).lower()
            need(re.fullmatch("[0-9a-f]{64}", h) and int(d["size"]) >= 0, "invalid SHA256 or size")
        files.append((name, h))
    s["_files"] = files


def derive(resolved):
    for n, s in resolved.items():
        inputs(s)
        deps = {d: resolved[d]["hash"] for d in s["_deps"]}
        s["_hashes"] = deps
        data = [
            "fix-1",
            n,
            s["package"]["version"],
            sorted(s["_files"]),
            [sha(b) for b in s["_patchdata"]],
            s.get("source", {}).get("strip", "auto"),
            [(d["name"], d.get("extract", True)) for d in s.get("source", {}).get("distfiles", [])],
            s["_records"],
            s.get("source", {}).get("wrksrc"),
            s.get("build", {}),
            s.get("env", {}),
            deps,
        ]
        s["deriver"] = digest(data)
        s["hash"] = s["deriver"][:12]


def directory(n, v, h):
    need(re.fullmatch("[a-f0-9]{12}", h), "invalid store hash")
    return STORE / (h + "-" + identifier(n) + "-" + identifier(v))


def output(s):
    p = s["package"]
    return directory(p["name"], p["version"], s["hash"])


def entry(s):
    return {
        "name": s["package"]["name"],
        "version": s["package"]["version"],
        "repo": s["_repo"],
        "hash": s["hash"],
        "deriver": s["deriver"],
        "deps": s["_hashes"],
        "distfiles": dict(s["_files"]),
    }


# Signed caches
def fingerprint(info):
    return (
        "fix-cache-1;{};{};{};{};{};{};{}".format(
            info["hash"],
            info["name"],
            info["version"],
            info["nar_sha256"],
            info["size"],
            info["compression"],
            ",".join(sorted(info["dependencies"])),
        )
    ).encode()


def caches():
    result = {}
    for cache in config.get("caches", []):
        result[cache["name"]] = cache
    order = {}
    for c in project.get("caches", []):
        if isinstance(c, str):
            need(c in result, "unknown cache " + c)
            c = result[c]
        order[c["name"]] = c
    for n, c in result.items():
        order.setdefault(n, c)
    if opt.cache:
        need(opt.cache in order, "unknown cache " + opt.cache)
        return [order[opt.cache]]
    return list(order.values())


def cache_read(c, fn):
    u = join(url(c["url"]), fn)
    if u.startswith("file:"):
        return request(u, missing=True)
    local = ROOT / "downloads" / sha(u.encode())
    if opt.offline:
        return local.read_bytes() if local.is_file() else None
    raw = request(u, missing=True)
    if raw is not None:
        atomic(local, raw)
    return raw


def zstd(data, decompress=False):
    try:
        import zstandard
    except ImportError:
        binary = shutil.which("zstd")
        need(binary, "zstd support needs zstd or the zstandard module")
        return subprocess.run(
            [binary, "-qdc" if decompress else "-qc"], input=data, stdout=subprocess.PIPE, check=True
        ).stdout
    if decompress:
        return zstandard.ZstdDecompressor().stream_reader(io.BytesIO(data)).read()
    return zstandard.ZstdCompressor().compress(data)


def check_store(d, m):
    need(d.is_dir() and not d.is_symlink(), "missing store entry " + d.name)
    meta = read(d / META)
    need(
        all(meta.get(k) == m[k] for k in ("name", "version", "deriver", "hash", "deps")),
        "store metadata mismatch " + d.name,
    )
    need(digest(snapshot(d, skipmeta=True)) == meta["nar_sha256"], "corrupt store entry " + d.name)
    return meta


def commit_store(temp, s, origin, env, log=""):
    need(not (temp / META).exists() and not (temp / META).is_symlink(), "reserved metadata path")
    meta = dict(
        entry(s), provenance=origin, env=env, log=log[-2048:], nar_sha256=digest(snapshot(temp))
    )
    atomic(temp / META, meta)
    temp.rename(output(s))


def substitute(s, env, waiting):
    h = s["hash"]
    for c in caches():
        cname = c["name"]
        try:
            raw = cache_read(c, h + ".info.json")
            if raw is None:
                continue
            info = json.loads(raw)
            keys = config.get("trusted-public-keys", [])
            if c.get("key"):
                keys = [k for k in keys if c["key"] in (k, k.split(":")[0])]
            if not signed(keys, info["sigs"], fingerprint(info)):
                print(f"{cname}: untrusted cache entry {h}", file=sys.stderr)
                continue
            need(
                all(info[k] == entry(s)[k] for k in ("hash", "name", "version", "deriver")),
                "wrong derivation",
            )
            need(info["compression"] in ("gzip", "zstd"), "unsupported compression")
            suffix = ".tar.gz" if info["compression"] == "gzip" else ".tar.zst"
            blob = cache_read(c, "nar/" + h + suffix)
            need(
                blob is not None and len(blob) == info["size"] and sha(blob) == info["archive_sha256"],
                "archive size or sha256 mismatch",
            )
            temp = download_dir / h
            temp.mkdir()
            unpack(blob if info["compression"] == "gzip" else zstd(blob, True), temp)
            listing = snapshot(temp)
            need(
                listing == info["listing"] and digest(listing) == info["nar_sha256"],
                "nar listing mismatch",
            )
            need(sorted(s["_hashes"].values()) == sorted(info["dependencies"]), "dependency mismatch")

            def install_verified():
                for n, v in s["_hashes"].items():
                    need(any(STORE.glob(v + "-" + n + "-*")), cname + ": missing dependency " + n)
                need(snapshot(temp) == listing, cname + ": staged entry changed")
                commit_store(temp, s, "substituted from " + cname, env)
                say("substituted", s["package"]["name"], "from", cname)

            waiting[s["package"]["name"]] = install_verified
            return True
        except (KeyError, TypeError, Error, ValueError, OSError, tarfile.TarError) as e:
            raise Error(f"{cname}: invalid cache entry {h}: {e}") from e
    return False


def publish(packages):
    target = opt.to or (caches()[0]["url"] if opt.cache else None)
    need(target, "select --cache NAME or --to URL")
    base = url(target)
    key, seed = secret(opt.key or ROOT / "signing.key")
    pending = []
    for n, m in packages.items():
        d = directory(n, m["version"], m["hash"])
        meta = check_store(d, m)
        for dep, h in m["deps"].items():
            need(dep in packages and packages[dep]["hash"] == h, "incomplete closure " + n)
        pending.append((d, meta))
    request(join(base, "nix-cache-info"), b"StoreDir: ~/.fix/store\nFormat: 1\nWantMassQuery: 0\n")
    for d, m in pending:
        listing = snapshot(d, skipmeta=True)
        buf = io.BytesIO()
        with tarfile.open(fileobj=buf, mode="w:gz" if opt.compression == "gzip" else "w") as tar:
            for path, *_ in listing:
                tar.add(d / path, arcname=path, recursive=False)
        blob = buf.getvalue()
        if opt.compression == "zstd":
            blob = zstd(blob)
        info = {k: m[k] for k in ("name", "version", "hash", "nar_sha256", "deriver")}
        info.update(
            size=len(blob),
            archive_sha256=sha(blob),
            listing=listing,
            compression=opt.compression,
            dependencies=sorted(m["deps"].values()),
        )
        info["sigs"] = [key + ":" + b64(sign(seed, fingerprint(info)))]
        suffix = ".tar.gz" if opt.compression == "gzip" else ".tar.zst"
        request(join(base, "nar/" + m["hash"] + suffix), blob)
        request(join(base, m["hash"] + ".info.json"), canonical(info))
        say("pushed", d.name)


# Landlock ABI 3 handles truncation as well as creation and file access.
def filesystem_sandbox(libc, writable, dependencies):
    abi = libc.syscall(444, 0, 0, 1)
    if abi < 3:
        return False
    rights = (1 << 15) - 1
    mask = ctypes.c_uint64(rights)
    fd = libc.syscall(444, ctypes.byref(mask), 8, 0)
    if fd < 0:
        os._exit(125)

    def grant(path, access):
        if not path.exists():
            return
        if not path.is_dir():
            access &= 1 | 2 | 4 | 16384
        handle = os.open(path, os.O_PATH | os.O_CLOEXEC)
        try:
            rule = ctypes.create_string_buffer(struct.pack("=Qi", access, handle))
            if libc.syscall(445, fd, 1, ctypes.byref(rule), 0):
                os._exit(125)
        finally:
            os.close(handle)

    for path in writable:
        grant(path, rights)
    for path in dependencies:
        grant(path, 1 | 4 | 8)
    for path in (
        "/usr",
        "/lib",
        "/lib64",
        "/bin",
        "/etc/ld.so.cache",
        "/etc/alternatives",
        "/etc/localtime",
        "/dev/urandom",
        "/dev/random",
    ):
        grant(Path(path), 1 | 4 | 8)
    grant(Path("/dev/null"), 2 | 4 | 16384)
    if libc.syscall(446, fd, 0):
        os._exit(125)
    os.close(fd)
    return True


# Install the network filter after closing inherited descriptors.
def offline_child(writable=(), dependencies=()):
    linux = platform.system() == "Linux"
    machine = platform.machine()
    if not linux or machine not in ("x86_64", "aarch64"):
        os._exit(125)
    x86 = machine == "x86_64"
    arch = 0xC000003E if x86 else 0xC00000B7
    denied = (
        [
            41,
            42,
            43,
            44,
            45,
            46,
            47,
            48,
            49,
            50,
            51,
            52,
            53,
            54,
            55,
            101,
            155,
            165,
            166,
            272,
            288,
            299,
            307,
            308,
            310,
            311,
        ]
        if x86
        else [39, 40, 41, 97, 117, *range(198, 213), 242, 243, 268, 269, 270, 271]
    )
    denied += [425, 426, 427, 438]
    ins = [(32, 0, 0, 4), (21, 1, 0, arch), (6, 0, 0, 0x80000000), (32, 0, 0, 0)]
    if x86:
        ins.extend([(53, 0, 1, 0x40000000), (6, 0, 0, 0x50001)])
    for nr in denied:
        ins.extend([(21, 0, 1, nr), (6, 0, 0, 0x50000 | errno.EPERM)])
    ins.append((6, 0, 0, 0x7FFF0000))
    buf = ctypes.create_string_buffer(b"".join(struct.pack("HBBI", *i) for i in ins))
    prog = ctypes.create_string_buffer(struct.pack("@HP", len(ins), ctypes.addressof(buf)))
    libc = ctypes.CDLL(None)
    if libc.prctl(38, 1, 0, 0, 0):
        os._exit(125)
    if writable:
        filesystem_sandbox(libc, writable, dependencies)
    if libc.prctl(22, 2, ctypes.byref(prog), 0, 0):
        os._exit(125)


def workspace(s):
    return ROOT / "build" / output(s).name


def interpolate(s, text, deps, final=False):
    w = workspace(s)
    values = {
        "out": output(s) if final else ROOT / "stage" / output(s).name,
        "src": w / "src",
        "name": s["package"]["name"],
        "version": s["package"]["version"],
        "distdir": w / "dist",
        "jobs": opt.jobs,
    }
    for dep in s["_deps"]:
        values["dep:" + dep] = output(deps[dep])
    return re.sub(r"%\(([^)]+)\)s", lambda m: str(values[m[1]]), str(text))


def exports(s, deps, final=True):
    result = {}
    for k, v in s.get("env", {}).items():
        need(re.fullmatch(r"[A-Za-z_]\w*", k), "invalid environment variable")
        result[k] = interpolate(s, v, deps, final)
    return result


def relocate(directory, src, dst):
    old, new = os.fsencode(src), os.fsencode(dst)
    need(len(old) == len(new), "unequal store prefix lengths")
    for f in directory.rglob("*"):
        if f.is_symlink():
            link = os.readlink(f)
            if link.startswith(str(src) + "/"):
                rel = os.path.relpath(link, str(f.parent))
                f.unlink()
                f.symlink_to(rel)
        elif f.is_file():
            data = f.read_bytes()
            if old in data:
                mode = f.stat().st_mode & 0o777
                f.chmod(mode | 0o200)
                f.write_bytes(data.replace(old, new))
                f.chmod(mode)


def build_one(s, resolved):
    name = s["package"]["name"]
    say("building", name)
    w = workspace(s)
    target = output(s)
    stage = ROOT / "stage" / target.name
    for p in [w, stage]:
        if p.exists():
            shutil.rmtree(p)
        p.mkdir(mode=0o700)
    try:
        src = w / "src"
        dist = w / "dist"
        home = w / "home"
        for p in [src, dist, home, w / "tmp"]:
            p.mkdir()
        if "_origin" in s:
            copy_snapshot(s["_origin"], src, s["_records"])
        for d in s.get("source", {}).get("distfiles", []):
            alg = next(a for a in ("sha256", "sha512", "blake2s", "sha1") if a in d)
            raw = (DIST / (alg + "-" + str(d[alg]).lower())).read_bytes()
            need(checked(raw, d, name) == dict(s["_files"])[d["name"]], "changed distfile")
            path = dist / relative(d["name"])
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(raw)
            if d.get("extract", True):
                unpack(raw, src)
        wd = s.get("source", {}).get("wrksrc")
        cwd = src / relative(wd) if wd else tree_root(src) if s["_files"] else src
        need(cwd.is_dir() and not cwd.is_symlink(), "missing WRKSRC")
        paths = [output(resolved[d]) for d in s["_deps"]]
        env = {
            "HOME": str(home),
            "PATH": os.pathsep.join([str(p / "bin") for p in paths] + ["/usr/bin", "/bin"]),
            "LC_ALL": "C",
            "TZ": "UTC",
            "SOURCE_DATE_EPOCH": "1",
            "FIX_OUT": str(stage),
            "FIX_SRC": str(src),
            "FIX_DISTDIR": str(dist),
            "TMPDIR": str(w / "tmp"),
        }
        for d in s["_deps"]:
            env.update(exports(resolved[d], resolved))
            env["FIX_DEP_" + re.sub(r"\W", "_", d.upper())] = str(output(resolved[d]))
        env.update(exports(s, resolved, False))
        log = ""

        def run(argv, stdin=b""):
            nonlocal log
            proc = subprocess.run(
                argv,
                cwd=cwd,
                env=env,
                input=stdin,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                preexec_fn=functools.partial(offline_child, (w, stage), paths),
                close_fds=True,
            )
            msg = proc.stdout.decode(errors="replace")
            log = (log + msg)[-4096:]
            if opt.v:
                trace(msg.rstrip())
            need(proc.returncode != 125, "offline sandbox unavailable")
            need(proc.returncode == 0, "build failed for " + name + "\n" + log)

        for data in s["_patchdata"]:
            strip = 1 if re.search(rb"(?m)^\+\+\+ b/", data) else 0
            run(
                [
                    "/usr/bin/patch",
                    "--batch",
                    "--forward",
                    "-p" + str(int(s["source"].get("strip", strip))),
                ],
                data,
            )
        steps = s.get("build", {}).get("steps", [])
        need(steps, "no build steps for " + name)
        run(
            [
                "/bin/bash",
                "-e",
                "-o",
                "pipefail",
                "-c",
                "\n".join(interpolate(s, step, resolved) for step in steps),
            ]
        )
        for path in s["build"].get("plist", []):
            need((stage / relative(path)).exists(), "PLIST missing " + path)
        relocate(stage, stage, target)
        if target.exists():
            old = check_store(target, entry(s))
            need(
                digest(snapshot(stage)) == old["nar_sha256"],
                "non-reproducible rebuild, keeping existing entry",
            )
        else:
            commit_store(stage, s, "built", exports(s, resolved), log)
    finally:
        if stage.exists():
            shutil.rmtree(stage)
        if w.exists():
            shutil.rmtree(w)


# Immutable generations. A project path identifies a distinct environment.
def genpath(i):
    return envdir / (str(int(i)) + ".json")


def current(directory=None):
    d = directory or envdir
    f = d / "current"
    return int(f.read_text()) if f.exists() else 0


def numbers(d):
    return sorted((int(p.stem) for p in d.glob("*.json") if p.stem.isdigit()), reverse=True)


def active():
    i = current()
    if not i:
        return {"packages": {}, "roots": {}}
    need(genpath(i).exists(), "missing current generation")
    return read(genpath(i))


def switch(i):
    need(i > 0 and genpath(i).is_file(), "unknown generation")
    atomic(envdir / "current", str(i).encode())
    say("generation", i)


def record(roots, packages, recipes, write_lock):
    envdir.mkdir(parents=True, exist_ok=True)
    old = active()
    lock = {"roots": roots, "packages": packages}
    if write_lock:
        atomic(
            lockfile,
            dict(
                lock,
                recipes=recipes,
                repo_order=[r["name"] if isinstance(r, dict) else r for r in project.get("repos", [])],
            ),
        )
    if old["packages"] == packages and old["roots"] == roots and current():
        say("unchanged generation", current())
        return
    serial = envdir / "last"
    n = 1 + max([int(serial.read_text()) if serial.exists() else 0] + numbers(envdir))
    atomic(serial, str(n).encode())
    atomic(genpath(n), dict(lock, timestamp=datetime.datetime.now(datetime.timezone.utc).isoformat()))
    switch(n)


def closure(packages, names):
    result = {}

    def walk(n, chain):
        need(n not in chain, "dependency cycle: " + " -> ".join(chain + [n]))
        need(n in packages, "missing dependency " + n)
        if n in result:
            return
        for d, h in packages[n]["deps"].items():
            walk(d, chain + [n])
            need(result[d]["hash"] == h, "inconsistent dependency " + d)
        result[n] = packages[n]

    for n in names or packages:
        walk(n, [])
    return result


def collect():
    roots = {}
    for d in GEN.iterdir():
        if not d.is_dir():
            continue
        for i in numbers(d):
            f = d / (str(i) + ".json")
            if opt.d and i != current(d):
                say("prune", d.name, i)
                if not opt.dry_run:
                    f.unlink()
                continue
            for m in read(f)["packages"].values():
                roots.setdefault(m["hash"], []).append(d.name + "/" + str(i))
    for p in sorted(STORE.iterdir()):
        h = p.name.split("-")[0]
        if h in roots:
            say("keep", p.name, "generations", *roots[h])
        elif re.fullmatch("[0-9a-f]{12}", h) and p.is_dir() and not p.is_symlink():
            say("collect", p.name)
            if not opt.dry_run:
                shutil.rmtree(p)


def build(roots, cmd):
    # Pin the exact recipe and dependency closure until an explicit upgrade.
    lock = read(lockfile)
    if (
        cmd == "pull"
        and roots
        and "recipes" in lock
        and all(
            n in lock["packages"]
            and selector(pin)[0] in (None, lock["packages"][n]["repo"])
            and matches(lock["packages"][n]["version"], selector(pin)[1])
            for n, pin in roots.items()
        )
    ):
        chosen = closure(lock["packages"], roots)
        resolved = {n: lock["recipes"][n] for n in chosen}
    elif (
        cmd != "upgrade"
        and "package" not in project
        and roots == lock.get("roots")
        and "recipes" in lock
        and [r["name"] if isinstance(r, dict) else r for r in project.get("repos", [])]
        == lock.get("repo_order", [])
    ):
        resolved = lock["recipes"]
        for n, s in resolved.items():
            if s["_repo"] == "local":
                current_recipe = ROOT / "local" / identifier(n) / "fix.yml"
                if current_recipe.is_file():
                    resolved = resolve(roots)
                    break
    else:
        resolved = resolve(roots)
    fields = (
        "package",
        "source",
        "build",
        "depends",
        "build_depends",
        "env",
        "_deps",
        "_patches",
        "_repo",
        "_dir",
    )
    recipes = {n: {k: s[k] for k in fields if k in s} for n, s in resolved.items()}
    derive(resolved)
    packages = {n: entry(s) for n, s in resolved.items()}
    if cmd == "fetch":
        for s in resolved.values():
            inputs(s, True)
        say("verified", len(resolved), "packages")
        return
    pending = []
    waiting = {}
    for n, s in resolved.items():
        need(not any(d in pending for d in s["_deps"]) or cmd != "pull", "missing cached dependency")
        if output(s).exists() and not opt.force:
            check_store(output(s), entry(s))
            continue
        if not opt.no_substitute and not opt.force:
            if substitute(s, exports(s, resolved), waiting):
                continue
        if cmd == "pull":
            raise Error("no trusted cache entry for " + n)
        pending.append(n)
    for n in pending:
        s = resolved[n]
        for d in s.get("source", {}).get("distfiles", []):
            need(distfile(s, d) == dict(s["_files"])[d["name"]], "source hash changed")
    for n, s in resolved.items():
        if n in waiting:
            waiting.pop(n)()
        elif n in pending:
            build_one(s, resolved)
    if cmd in ("install", "remove"):
        project["packages"] = roots
        atomic(manifest, project)
    # Record computed SHA256 for BSD recipes which originally carried only e.g. SHA512.
    for n, r in recipes.items():
        for d in r.get("source", {}).get("distfiles", []):
            d.setdefault("sha256", packages[n]["distfiles"][d["name"]])
    record(roots, packages, recipes, cmd != "pull" or not opt.words[1:])


def show(cmd, args):
    packages = active()["packages"]
    view = closure(packages, args)
    if cmd == "status":
        say("generation", current())
    if cmd == "tree":

        def display(n, indent):
            say(indent + n + " " + view[n]["version"])
            for d in view[n]["deps"]:
                display(d, indent + "  ")

        for n in args or active()["roots"]:
            display(n, "")
        return
    if cmd == "path":
        for n in args or view:
            say(directory(n, view[n]["version"], view[n]["hash"]))
        return
    for n, m in view.items():
        p = directory(n, m["version"], m["hash"])
        how = read(p / META).get("provenance", "missing")
        say(n, m["version"], m["hash"], how if cmd == "status" else "")


def shell(args):
    packages = active()["packages"]
    env = os.environ.copy()
    paths = []
    for n, m in closure(packages, []).items():
        p = directory(n, m["version"], m["hash"])
        paths.insert(0, str(p / "bin"))
        env.update(check_store(p, m)["env"])
    env["PATH"] = os.pathsep.join(paths + ["/usr/bin", "/bin"])
    env["FIX_GENERATION"] = str(current())
    if getattr(sys, "frozen", False):
        env["LD_LIBRARY_PATH"] = env.get("LD_LIBRARY_PATH_ORIG", "")
    os.execvpe((args or ["/bin/bash"])[0], args or ["/bin/bash"], env)


HELP = """fix [--file PATH] [-v|-q] [--offline] [--jobs N] [--no-substitute] COMMAND
  init [PACKAGE...] | install PACKAGE... | remove PACKAGE... | upgrade
  repo add NAME URL [--key NAME:BASE64|--insecure] | update [NAME] | list | remove NAME
  search TERM [--repo NAME] [--exact] [--versions] | fetch | build [-f]
  cache add NAME URL | list | remove NAME | keygen [-o FILE] | trust KEY | untrust NAME
  push [PACKAGE...] (--cache NAME | --to URL) [--key FILE] | pull [PACKAGE...] [--cache NAME]
  shell [-- CMD...] | path [PACKAGE] | tree | list | status | generations [--delete N]
  rollback [N] | gc [-d] [--dry-run] | purge [-y] | doctor | help | version"""


def options(argv):
    p = argparse.ArgumentParser(add_help=False, allow_abbrev=False)
    for flag in (
        "-q",
        "-v",
        "-d",
        "-y",
        "--offline",
        "--no-color",
        "--insecure",
        "--dry-run",
        "--exact",
        "--versions",
    ):
        p.add_argument(flag, action="store_true")
    p.add_argument("--no-substitute", "--build-from-source", action="store_true")
    p.add_argument("-f", "--force", action="store_true")
    p.add_argument("-h", "--help", action="store_true")
    p.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    p.add_argument("--file", default="fix.yml")
    p.add_argument("--compression", choices=["gzip", "zstd"], default="gzip")
    for flag in ("--delete", "--repo", "--cache", "--key", "--to", "-o"):
        p.add_argument(flag)
    p.add_argument("words", nargs="*")
    k = argv.index("--") if "--" in argv else len(argv)
    o = p.parse_intermixed_args(argv[:k])
    o.words.extend(argv[k + 1 :])
    return o


def configure(cmd, args):
    registry_key = "repos" if cmd == "repo" else "caches"
    rows = config.setdefault(registry_key, [])
    op = args[0] if args else "list"
    if op == "list":
        for r in rows:
            say(r["name"], r["url"], "insecure" if r.get("insecure") else "")
        return
    if op == "update" and cmd == "repo":
        found = False
        for r in rows:
            if len(args) == 1 or r["name"] == args[1]:
                refresh(r)
                found = True
        need(found, "no matching repositories")
        return
    need(len(args) > 1, "expected name")
    name = identifier(args[1])
    old = next((r for r in rows if r["name"] == name), None)
    if op == "remove":
        need(old, "unknown " + cmd)
        rows.remove(old)
    elif op == "add" and len(args) == 3:
        need(not old, "duplicate " + cmd)
        rec = {"name": name, "url": url(args[2])}
        if opt.key:
            if cmd == "repo":
                keypair(opt.key)
            rec["key"] = opt.key
        if cmd == "repo":
            need(not (opt.insecure and opt.key), "choose --key or --insecure")
            rec["insecure"] = opt.insecure
            refresh(rec)
        rows.append(rec)
    else:
        raise Error("invalid " + cmd + " operation")
    atomic(CONFIG, config)


def run(cmd, args):
    if cmd in ("repo", "cache"):
        configure(cmd, args)
    elif cmd == "keygen":
        p = Path(opt.o).expanduser() if opt.o else ROOT / "signing.key"
        seed = secrets.token_bytes(32)
        pk = public(seed)
        name = "fix-" + sha(pk)[:12]
        with os.fdopen(os.open(p, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600), "w") as f:
            f.write(f"fix-key-1 {name} {seed.hex()}\n")
        print(name + ":" + b64(pk))
    elif cmd in ("trust", "untrust"):
        need(len(args) == 1, "expected key")
        keys = config.setdefault("trusted-public-keys", [])
        name = keypair(args[0])[0] if cmd == "trust" else identifier(args[0])
        keys[:] = [k for k in keys if k.split(":")[0] != name]
        if cmd == "trust":
            keys.append(args[0])
        atomic(CONFIG, config)
    elif cmd == "init":
        need(not manifest.exists(), "manifest already exists")
        atomic(manifest, {"packages": requests_for(args)})
    elif cmd == "search":
        found = set()
        for n, recipes in sorted(registry().items()):
            for s in recipes:
                p = s["package"]
                term = " ".join(args).lower()
                if opt.repo and opt.repo != s["_repo"]:
                    continue
                if (
                    n.lower() != term
                    if opt.exact
                    else term not in (n + " " + p.get("description", "")).lower()
                ):
                    continue
                if not opt.versions and n in found:
                    continue
                say(n, p["version"], s["_repo"], p.get("description", ""))
                found.add(n)
    elif cmd in ("build", "fetch", "install", "upgrade", "remove", "pull"):
        roots = requests_for(project.get("packages", project.get("depends", {})))
        if "package" in project:
            roots = {project["package"]["name"]: "*"}
        if cmd == "install" or (cmd == "pull" and args):
            need(args, "expected package name")
            if cmd == "pull":
                roots = {}
            roots.update(requests_for(args))
        if cmd == "remove":
            need(args, "expected package name")
            view = active()["packages"]
            for n in args:
                required = [d for d in view if n in view[d]["deps"] and d not in args]
                need(not required, n + " required by " + ", ".join(required))
                need(n in roots, n + " is not a declared package")
                del roots[n]
        if cmd in ("build", "upgrade", "fetch"):
            need(manifest.exists(), "run fix init first")
        build(roots, cmd)
    elif cmd == "push":
        publish(closure(active()["packages"], args))
    elif cmd in ("tree", "list", "path", "status"):
        show(cmd, args)
    elif cmd == "generations":
        if opt.delete:
            i = int(opt.delete)
            need(i != current(), "cannot delete active generation")
            genpath(i).unlink()
        else:
            for i in numbers(envdir):
                say("*" if i == current() else " ", i, read(genpath(i))["timestamp"])
    elif cmd == "rollback":
        previous = [i for i in numbers(envdir) if i < current()]
        switch(int(args[0]) if args else (previous or [0])[0])
    elif cmd == "gc":
        collect()
    elif cmd == "purge":
        need(
            ROOT.resolve() not in (Path("/"), Path.home(), Path.cwd())
            and ROOT.resolve() not in Path.cwd().parents,
            "unsafe purge target",
        )
        if opt.y or input(f"Purge fix data in {ROOT} including signing.key? [y/N] ").lower() == "y":
            for name in ("store", "generations", "repos", "build", "distfiles", "stage", "downloads"):
                if (ROOT / name).is_dir():
                    shutil.rmtree(ROOT / name)
            for p in [CONFIG, ROOT / "signing.key"]:
                p.unlink(missing_ok=True)
    elif cmd == "doctor":
        for tool in ("bash", "make", "cc", "patch", "git"):
            say(tool, shutil.which(tool) or "missing")
        need(
            subprocess.call(["/bin/true"], preexec_fn=offline_child) == 0, "offline sandbox unavailable"
        )
        say("offline filter available")
        say(
            "Landlock ABI 3 available"
            if ctypes.CDLL(None).syscall(444, 0, 0, 1) >= 3
            else "Landlock unavailable, only build trusted recipes"
        )
    else:
        raise Error("unknown command, see fix help")


def main(argv):
    global opt, manifest, lockfile, config, project, envdir, download_dir
    opt = options(argv)
    cmd, *args = opt.words or ["help"]
    if opt.help or cmd == "help":
        print(HELP)
        return
    if cmd == "version":
        print(VERSION)
        return
    need(opt.jobs > 0, "--jobs must be positive")
    manifest = Path(opt.file).resolve()
    lockfile = manifest.with_suffix(".lock")
    need(manifest != lockfile, "manifest cannot be its own lockfile")
    envdir = GEN / (sha(str(manifest).encode())[:16])
    for p in [ROOT, STORE, REPOS, DIST, GEN, ROOT / "build", ROOT / "stage", ROOT / "local"]:
        p.mkdir(parents=True, exist_ok=True, mode=0o700)
    with (ROOT / "build.lock").open("a") as f:
        fcntl.flock(f, fcntl.LOCK_EX)
        config = read(CONFIG)
        project = read(manifest)
        if cmd == "shell":
            shell(args)
        elif cmd in ("build", "install", "pull", "fetch", "remove", "upgrade"):
            with tempfile.TemporaryDirectory(dir=ROOT / "stage") as tmp:
                download_dir = Path(tmp)
                run(cmd, args)
        else:
            run(cmd, args)


if __name__ == "__main__":
    try:
        main(sys.argv[1:])
    except (
        Error,
        OSError,
        ValueError,
        KeyError,
        TypeError,
        IndexError,
        SyntaxError,
        tarfile.TarError,
        subprocess.SubprocessError,
    ) as exc:
        print("fix:", exc, file=sys.stderr)
        sys.exit(1)
