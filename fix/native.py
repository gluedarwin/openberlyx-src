"""Source installs on the OB kernel. No build steps run on the host."""
import os
import sys
import re

ROOT = "/usr/pkgsrc/"
PREFIX = "/Home/.fix/"
_volume = os.statvfs("/Home")
LIMIT = _volume.f_blocks * _volume.f_frsize
CURSES = {"hexedit","nudoku","moon-buggy"}
PORTS = {
    "hexedit": ("editors/hexedit","Interactive hexadecimal editor"),
    "nudoku": ("games/nudoku","Terminal Sudoku"),
    "moon-buggy": ("games/moon-buggy","Lunar driving game"),
    "figlet": ("misc/figlet", "ASCII banners"),
    "par": ("textproc/par", "Paragraph formatter"),
    "zlib": ("devel/zlib", "Compression library and C headers"),
    "pngcheck": ("graphics/pngcheck", "Check PNG, JNG and MNG files"),
    "pigz": ("archivers/pigz", "Gzip compressor, single-threaded build"),
    "lzip": ("archivers/lzip", "LZMA compressor written in C++"),
}
CEXT = (".c", ".cc", ".cpp", ".cxx", ".C")
HEADERS = (".h", ".hh", ".hpp", ".hxx", ".inc", ".inl", ".ipp", ".tcc")
FILES = "adler32 compress crc32 deflate gzclose gzlib gzread gzwrite infback inffast inflate inftrees trees uncompr zutil"
PATCHES = {"figlet": ["figlet.c", "utf8.h"], "pngcheck": ["pngcheck.c"]}


def read(path):
    with open(path, "rb") as f:
        return f.read()


def write(path, data):
    if len(data) >= LIMIT:
        raise ValueError("file too large: " + path)
    with open(path, "xb") as f:
        if f.write(data) != len(data):
            raise OSError("incomplete write")


def run(*args):
    if os.spawnv(os.P_WAIT, args[0], args):
        raise ValueError("command failed: " + " ".join(args))


def simple(token):
    return (0 < len(token) < 58 and token[0].isalnum() and token.isascii() and
            all(c.isalnum() or c in "._+-" for c in token))


def port_path(token):
    name = token.split("/")[-1]
    if token in ("berlyxoffice", "misc/berlyxoffice"):
        return "misc/berlyxoffice"
    if token in ("luma","devel/luma"):
        return "devel/luma"
    if name==token and simple(name):
        record=receipt(name)
        if record and record[0] in ("lua/"+name, "local/"+name):
            return record[0]
    if name in PORTS:
        path = PORTS[name][0]
        if token not in (path, name):
            raise ValueError("use " + path)
        return path
    if token == name and simple(name):
        local = [path for path in runtime_packages() if path.endswith("/"+name)]
        if len(local)==1:
            return local[0]
        matches = []
        with open(ROOT+"catalog.tsv","rb") as catalog:
            suffix = ("/"+name).encode()
            for line in catalog.read().splitlines():
                path = line.partition(b"\t")[0]
                if path.endswith(suffix):
                    matches.append(path.decode())
        if len(matches)==1:
            return matches[0]
        if matches:
            raise ValueError("choose one of " + ", ".join(matches))
        raise ValueError("no catalog match for "+name+", try category/package")
    parts = token.split("/")
    if len(parts) != 2 or not all(map(simple, parts)):
        raise ValueError("use category/package")
    return token


def receipt(name):
    try:
        path, version, deps, items = read(PREFIX+"."+name).decode().splitlines()
    except FileNotFoundError:
        return None
    if (path.count("/")!=1 or port_path(path).split("/")[-1] != name or not simple(version) or
            not all(map(simple, deps.split())) or not all(map(simple, items.split()))):
        raise ValueError("invalid receipt for " + name)
    return path, version, deps.split(), items.split()


def installed():
    if os.path.isdir(PREFIX):
        for entry in os.listdir(PREFIX):
            if entry.startswith(".") and simple(entry[1:]):
                yield entry[1:], receipt(entry[1:])


def publish(name, port, version, deps, items):
    # Stage the entire package before changing the installed version.
    prior = receipt(name)
    if prior and prior[0] != port:
        raise ValueError("installed name collision with " + prior[0])
    previous = prior[3] if prior else []
    for item in items:
        if not simple(item) or (item not in previous and os.path.exists(PREFIX+item)):
            raise ValueError("file conflict: " + item)
    record = "\n".join([port, version, " ".join(deps), " ".join(items)])+"\n"
    items["."+name] = (record.encode(), 0o644)
    remove = [v for v in previous if v not in items]
    temp = PREFIX+".txn-"+os.urandom(4).hex()
    os.mkdir(temp, 0o700)
    backup, changed = [], []
    try:
        for item, (data, mode) in items.items():
            write(temp+"/"+item, data)
            os.chmod(temp+"/"+item, mode)
        for item in list(items)+remove:
            if os.path.exists(PREFIX+item):
                os.rename(PREFIX+item, temp+"/_"+item)
                backup.append(item)
            if item in items:
                os.rename(temp+"/"+item, PREFIX+item)
                changed.append(item)
    except Exception:
        for item in changed:
            os.unlink(PREFIX+item)
        for item in backup:
            os.rename(temp+"/_"+item, PREFIX+item)
        raise
    finally:
        cleanup(temp)
    print("Installed " + version + " in " + PREFIX, flush=True)


def remove(name):
    if not simple(name):
        raise ValueError("invalid package")
    record = receipt(name)
    if not record:
        raise ValueError(name + " is not installed")
    for other, info in installed():
        if name in info[2]:
            raise ValueError(name + " is required by " + other)
    for item in record[3]:
        os.unlink(PREFIX+item)
    os.unlink(PREFIX+"."+name)
    print("Removed " + name)


def download(remote, leaf):
    run("/bin/fix", "--download", remote, leaf)
    return read(leaf)


def field(recipe, key):
    for line in recipe.splitlines():
        if line.startswith(key+"="):
            return line.split("=", 1)[1].split("#", 1)[0].strip()
    return ""


def dependencies(recipe):
    deps = []
    for line in recipe.replace("\\\n", " ").splitlines():
        line = line.split("#", 1)[0].strip()
        if re.match(r"^(?:BUILD_|TOOL_)?DEPENDS\s*\+?=", line):
            for dep in line.split("=", 1)[1].split():
                if ":../../" not in dep:
                    raise ValueError("unsupported dependency expression: " + dep)
                request, path = dep.rsplit(":../../", 1)
                deps.append((port_path(path), request))
        elif line.startswith(".include") and "/buildlink3.mk" in line:
            path = line.split("../../")[-1].split("/buildlink3.mk")[0]
            if not path.startswith("mk/"):
                deps.append((port_path(path), ""))
    return list(dict.fromkeys(deps))


def metadata(port, online):
    local = ROOT+port+"/"
    if online:
        print("Fetching NetBSD/pkgsrc " + port, flush=True)
        recipe = download(port+"/Makefile", "Makefile").decode()
    else:
        recipe = read(local+"Makefile").decode()
    base = field(recipe, "DISTNAME")
    # Expand only literal assignments. Shell functions and bmake modifiers
    # must not become executable instructions in downloaded metadata.
    for _ in range(8):
        ref = re.search(r"\$\{([A-Za-z_][A-Za-z0-9_]*)\}", base)
        if not ref:
            break
        value = field(recipe,ref[1])
        if not simple(value):
            break
        base = base.replace(ref[0],value)
    if not simple(base):
        raise ValueError(port + " needs pkgsrc variable expansion")
    if port == "devel/zlib":
        if base != field(read(local+"Makefile").decode(),"DISTNAME"):
            raise ValueError("zlib FILESDIR version changed")
        return base, {}, recipe
    info = download(port+"/distinfo", "distinfo") if online else read(local+"distinfo")
    if online and port.split("/")[-1] in PORTS:
        if info.splitlines()[1:] != read(local+"distinfo").splitlines()[1:]:
            raise ValueError("pkgsrc metadata changed, refusing stale patches")
    checks = {}
    for line in info.decode().splitlines():
        if " (" in line and ") = " in line:
            method, tail = line.split(" (",1)
            leaf, digest = tail.split(") = ",1)
            checks[method, leaf] = digest
    return base, checks, recipe


def extract(data, filename, checks):
    import _sha2, _blake2, zlib
    if (len(data) != int(checks["Size", filename].split()[0]) or
        _sha2.sha512(data).hexdigest() != checks["SHA512", filename] or
        _blake2.blake2s(data).hexdigest() != checks["BLAKE2s", filename]):
        raise ValueError("NetBSD distinfo verification failed")
    print("Verified " + filename + " (SHA512, BLAKE2s)", flush=True)
    if filename.endswith(".xz"):
        import lzma
        stream = lzma.LZMADecompressor(memlimit=48*1024*1024)
    elif filename.endswith((".bz2",".tbz2")):
        import bz2
        stream = bz2.BZ2Decompressor()
    else:
        stream = zlib.decompressobj(31)
    blob = stream.decompress(data, 20 * 1024 * 1024)
    if not stream.eof:
        raise ValueError("oversized or incomplete tar archive")
    sources = []
    i = 0
    while i + 512 <= len(blob) and blob[i]:
        entry = blob[i:i+512]
        i += 512
        size = int(entry[124:136].strip(b" \0"),8)
        path = entry[:100].split(b"\0")[0].decode()
        if size < 0 or i+size > len(blob):
            raise ValueError("bad tar member")
        # Only accept regular source files. Never execute fetched shell recipes.
        if entry[156] in (0,48) and "/" in path:
            leaf = path.split("/",1)[1]
            if filename=="nudoku-4.0.0.tar.gz" and leaf.startswith("src/"):
                leaf=leaf[4:]
            if leaf in ("Makefile", "Makefile.in", "GNUmakefile") and size < 262144:
                write("src."+leaf,blob[i:i+size])
            if leaf == "fonts/standard.flf":
                write("standard.flf",blob[i:i+size])
            if simple(leaf) and leaf.endswith(CEXT+HEADERS):
                if leaf.endswith(CEXT):
                    sources.append(leaf)
                write(leaf,blob[i:i+size])
        i += (size+511) & ~511
    return sources


def fetch_sources(port, version, checks, online):
    name = port.split("/")[-1]
    if name == "zlib":
        # pkgsrc supplies source files directly for this port, with no distfile.
        folder = ROOT+port+"/files/"
        for leaf in os.listdir(folder):
            if leaf.endswith((".c",".h")):
                write(leaf, read(folder+leaf))
        return [f+".c" for f in FILES.split()]
    suffixes = (".tar.gz", ".tgz", ".tar.xz", ".tar.bz2", ".tbz2")
    files = [leaf for method,leaf in checks if method=="Size" and leaf.endswith(suffixes)]
    if len(files)!=1 or not simple(files[0]):
        raise ValueError("expected one gzip, xz or bzip2 source archive")
    filename = files[0]
    if any((key,filename) not in checks for key in ("SHA512","BLAKE2s","Size")):
        raise ValueError("requires a distfile with SHA512 and BLAKE2s")
    if int(checks["Size",filename].split()[0]) >= LIMIT:
        raise ValueError("distfile exceeds the available volume limit")
    if online:
        data = download(filename,"distfile")
    else:
        data = read(ROOT+"distfiles/"+filename)
    sources = extract(data, filename, checks)
    for method, patch in checks:
        if name in PORTS or method!="SHA1":
            continue
        if patch in ("patch-Makefile","patch-Makefile.in","patch-GNUmakefile"):
            # The native builder supplies the compiler and install rules itself.
            continue
        if not patch.startswith("patch-") or not simple(patch[6:]) or not patch.endswith(CEXT+HEADERS):
            raise ValueError("requires a custom pkgsrc patch: "+patch)
        import _sha1
        raw = download(port+"/patches/"+patch,patch)
        body = raw.partition(b"\n")[2]
        if _sha1.sha1(body).hexdigest() != checks[method,patch]:
            raise ValueError("pkgsrc patch checksum mismatch")
        dest=patch[6:]
        if not os.path.isfile(dest):
            raise ValueError("patch target missing: "+dest)
        lines = [line.split()[1].decode() for line in body.splitlines()
                 if line.startswith((b"--- ", b"+++ ")) and len(line.split())>1]
        if lines not in ([dest+".orig",dest],[dest,dest]):
            raise ValueError("expected a single top-level patch for "+dest)
        run("/bin/patch","-p0","-i",patch,dest)
    for leaf in PATCHES.get(name, []):
        patch = ROOT+port+"/patches/patch-"+leaf
        run("/bin/patch","-p0","-i",patch)
    return sources


def source_options(sources, version, recipe):
    # GNU and BSD make projects commonly list the translation units in
    # OBJS. Honor literal lists so test drivers and compatibility files do
    # not accidentally get linked into the program.
    flags = []
    make = ""
    for filename in ("src.GNUmakefile","src.Makefile","src.Makefile.in"):
        if os.path.isfile(filename):
            make = read(filename).decode(errors="replace").replace("\\\n"," ")
            break
    objects = re.search(r"(?mi)^objs\s*:?=\s*([^\n#]+)",make)
    if objects:
        names = [x[:-2] for x in objects[1].split() if x.endswith(".o")]
        selected = [f for f in sources if f.rsplit(".",1)[0] in names]
        if names and len(names)==len(selected):
            sources=selected
    if "-DPROGVERSION=" in make:
        flags.append('-DPROGVERSION="'+version.rsplit("-",1)[-1]+'"')
    for line in (make+"\n"+recipe).splitlines():
        if re.match(r"^(CFLAGS|CXXFLAGS|CPPFLAGS)\s*\+?=",line):
            for token in line.split("=",1)[1].split():
                if re.fullmatch(r"-D[A-Za-z_][A-Za-z0-9_]*(=[A-Za-z0-9_]+)?|-std=[A-Za-z0-9+]+",token):
                    flags.append(token)
    return sources, list(dict.fromkeys(flags))[:12]


PROFILES = {"release": ["-O2"], "size": ["-Os"], "debug": ["-Og", "-g", "-Wall"]}
SWITCHES = {"--debug": "-g", "--warnings": "-Wall", "--static": "-static",
            "--werror": "-Werror", "--pedantic": "-Wpedantic", "--extra": "-Wextra",
            "--frame-pointer": "-fno-omit-frame-pointer"}


def build_options(args):
    """Only accept individual compiler arguments. No shell or response files."""
    flags, packages = [], []
    for arg in args:
        if arg.startswith("--opt=") and arg[6:] in ("0","1","2","3","s","g"):
            flags.append("-O"+arg[6:])
        elif arg.startswith("--define=") and re.fullmatch(
                r"[A-Za-z_][A-Za-z_0-9]*(=[A-Za-z_0-9.+-]+)?",arg[9:]):
            flags.append("-D"+arg[9:])
        elif arg.startswith("--std=") and re.fullmatch(
                r"(gnu|c)(89|99|11|17|23)|(gnu|c)\+\+(11|14|17|20|23)",arg[6:]):
            flags.append("-std="+arg[6:])
        elif arg.startswith("--profile=") and arg[10:] in PROFILES:
            flags.extend(PROFILES[arg[10:]])
        elif arg.startswith("--undef=") and re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*",arg[8:]):
            flags.append("-U"+arg[8:])
        elif arg in SWITCHES:
            flags.append(SWITCHES[arg])
        elif arg.startswith("-"):
            raise ValueError("unknown or invalid build option: "+arg)
        else:
            packages.append(arg)
    if len(flags)>16 or any(len(f)>100 for f in flags):
        raise ValueError("build options too long")
    return packages,flags


def build(name, port, version, sources, deps, library, recipe, options=()):
    import zlib
    print("Compiling " + port + " on OpenBerlyx", flush=True)
    flags, libs = [], []
    if name in CURSES:
        flags = ["-std=gnu11", "-w", '-DVERSION="'+version.rsplit("-",1)[1]+'"']
        libs = ["/usr/lib/libncursesw.so.6"]
        if name == "hexedit":
            write("config.h", read(ROOT+port+"/config.h"))
        elif name == "nudoku":
            sources = ["main.c", "sudoku.c"]
        else:
            flags += ["-DRETSIGTYPE=void","-DHAVE_ERRNO_H","-DHAVE_TERMIOS_H",
                      "-DHAVE_SYS_SELECT_H","-DHAVE_GETOPT_LONG","-DHAVE_GETOPT_H",'-DSCORE_DIR="/Home"']
            # Avoid the wide-character ncurses key_name declaration.
            data=read("keyboard.c").replace(b"key_name",b"mb_key_name")
            os.unlink("keyboard.c")
            write("keyboard.c",data)
    if name == "figlet":
        sources = "figlet.c zipio.c crc.c inflate.c utf8.c".split()
    if name == "par":
        sources = "par.c buffer.c charset.c errmsg.c reformat.c".split()
    if name == "pigz":
        sources = ["pigz.c", "try.c"]
    if name not in PORTS:
        sources,flags=source_options(sources,version,recipe)
    if not sources:
        raise ValueError(port+" has no root-level sources. A build recipe is required.")
    if name == "figlet":
        flags = ['-std=gnu17', '-DDEFAULTFONTDIR="/Home/.fix"', '-DDEFAULTFONTFILE="standard"', "-DTLF_FONTS"]
    if name == "pigz":
        flags = ["-DNOTHREAD", "-DNOZOPFLI"]
    if name == "lzip":
        flags = ['-DPROGVERSION="'+version[5:]+'"']
    if name == "zlib":
        flags = ["-DZ_HAVE_UNISTD_H"]
    flags.extend(options)
    pending = list(deps)
    linked = set()
    while pending:
        dep = pending.pop(0)
        if dep in linked:
            continue
        linked.add(dep)
        _, _, more, items = receipt(dep)
        pending.extend(more)
        libs.extend(PREFIX+item for item in items if item.endswith(".a"))
    if deps:
        flags.append("-I"+PREFIX)
    if library or len(sources) > 24:
        objects = []
        for i,src in enumerate(sources):
            print("  CC " + src,flush=True)
            run("/bin/gcc" if src.endswith(".c") else "/bin/g++", "-c", *flags, src, "-o", "unit%d.o" % i)
            objects.append("unit%d.o" % i)
    if library:
        archive = "libz.a" if name=="zlib" else (name if name.startswith("lib") else "lib"+name)+".a"
        for i in range(0,len(objects),24):
            run("/bin/ar", "rcs", archive, *objects[i:i+24])
        headers = ["zlib.h","zconf.h"] if name=="zlib" else [f for f in os.listdir(".") if f.endswith(HEADERS)]
        return {f:(read(f),0o644) for f in headers+[archive]}
    compiler = "/bin/g++" if any(not f.endswith(".c") for f in sources) else "/bin/gcc"
    if len(sources)>24:
        # Keep both the ABI argv and the compiler driver argument list short.
        write("objects.rsp", (" ".join(objects)+"\n").encode())
        sources = ["-Wl,@objects.rsp"]
    run(compiler, *([] if "-g" in flags else ["-s"]), "-o", "program.out", *flags, *sources, *libs)
    binary = read("program.out")
    if not binary.startswith(b"\x7fELF\x02\x01"):
        raise ValueError("expected a 64-bit ELF")
    compressed = b"OBZ1"+len(binary).to_bytes(4,"little")+zlib.compress(binary,6)[2:-4]
    items = {name:(compressed,0o755)}
    if name=="figlet":
        items["standard.flf"] = (read("standard.flf"),0o644)
    return items


def cleanup(path):
    for item in os.listdir(path):
        os.unlink(path+"/"+item)
    os.rmdir(path)


def runtime_packages():
    packages = {}
    for line in read("/usr/lib/fix/ports.tsv").decode().splitlines():
        path, cmd, version, libs = line.split("\t")
        packages[path] = (cmd, version, libs.split(",") if libs else [])
    return packages


def link_runtime(port, record):
    cmd, version, libs = record
    if not simple(cmd):
        raise ValueError("invalid command name")
    # Read only literal SDK search paths from the immutable platform file.
    platform = read(ROOT+"mk/platform/OpenBerlyx.mk").decode()
    dirs = re.search(r"^_OPSYS_LIB_DIRS[?]=[ \t]*(.+)$", platform, re.M)[1].split()
    for lib in libs:
        if not any(os.path.isfile(p+"/"+lib) for p in dirs):
            raise ValueError(port+" requires "+lib)
    sdk = {"python312":"/bin/python3", "gmake":"/bin/make", "bmake":"/bin/bmake"}
    executable = sdk.get(cmd, "/usr/lib/fix/bin/"+cmd)
    with open(executable, "rb") as stream:
        if stream.read(4) != b"\x7fELF":
            raise ValueError("invalid runtime image")
    # A tiny per-user command references a read-only executable. Deleting a
    # receipt never invalidates a shared library used by another program.
    options = {"xz":" -T1", "zstd":" --single-thread --no-asyncio"}
    script = ('#!/bin/sh\nexec '+executable+options.get(cmd, "")+' "$@"\n').encode()
    name = port.split("/")[-1]
    publish(name, port, version, [], {cmd: (script, 0o755)})


OFFICE = "misc/berlyxoffice"
OFFICE_INDEX = "/usr/lib/fix/office.tsv"


def install_office(mode):
    """Only fetch data files named and hashed by the read-only system manifest."""
    import _sha2
    lines = read(OFFICE_INDEX).decode("ascii").splitlines()
    if not lines or not simple(lines[0]) or not 5 <= len(lines) <= 34:
        raise ValueError("invalid BerlyxOffice manifest")
    version, items = lines[0], {}
    for i, line in enumerate(lines[1:], 1):
        leaf, size, digest = line.split()
        if not simple(leaf) or leaf in items or not 0 < int(size) < LIMIT:
            raise ValueError("invalid Office file")
        print("BerlyxOffice %d/%d  %s" % (i, len(lines)-1, leaf), flush=True)
        if mode == "offline":
            data = read("/Home/berlyxoffice/"+leaf)
        else:
            tmp = "/tmp/office-"+os.urandom(5).hex()
            try:
                data = download("berlyxoffice/"+leaf, tmp)
            finally:
                if os.path.exists(tmp):
                    os.unlink(tmp)
        if len(data) != int(size) or _sha2.sha256(data).hexdigest() != digest:
            raise ValueError("size or SHA-256 mismatch for "+leaf)
        items[leaf] = (data, 0o755 if leaf=="berlyxoffice" else 0o644)
    if list(items)[:3] != ["berlyxoffice", "office-native.so", "office.lua"]:
        raise ValueError("incomplete Office manifest")
    publish("berlyxoffice", OFFICE, version, [], items)


def build_rust(token, options):
    """Use the guest compiler. A failed build leaves any installed application intact."""
    if not os.path.isfile("/bin/rustc") or not os.path.isfile("/bin/cargo"):
        raise ValueError("boot with the Rust SDK to build Rust source")
    if options not in list(PROFILES.values()):
        raise ValueError("Rust builds accept --profile=release, size or debug")
    office = token in (OFFICE, "berlyxoffice")
    src = os.path.abspath("/Home/berlyxoffice/Cargo.toml" if office else token)
    if office and not os.path.isfile(src):
        src = "/usr/src/berlyxoffice/Cargo.toml"
    if not os.path.isfile(src):
        raise ValueError("missing source file "+src)
    manifest = os.path.basename(src) == "Cargo.toml"
    if office:
        name = "berlyxoffice"
    elif manifest:
        import tomllib
        name = tomllib.loads(read(src).decode())["package"]["name"]
    else:
        name = os.path.splitext(os.path.basename(src))[0]
    if not simple(name) or (not office and name in ("luma", "berlyxoffice")):
        raise ValueError("invalid or reserved package name")
    profile = next(k for k, v in PROFILES.items() if v == options)
    output = "/tmp/fix-"+os.urandom(5).hex()
    print("Building "+name+" on OpenBerlyx with Rust", flush=True)
    try:
        if manifest:
            profile = "ob" if office else "dev" if profile == "debug" else "release"
            directory = os.path.dirname(src)
            dest = "/tmp/office-target" if office else directory+"/target"
            argv = ["/bin/cargo", "build", "--offline", "-j1", "--manifest-path", src,
                    "--target-dir", dest, "--profile", profile]
            if office:
                argv += ["--locked", "-p", name]
            env = dict(os.environ, CARGO_INCREMENTAL="0", RUSTFLAGS="-C linker=gcc")
            if options == PROFILES["size"] and not office:
                env["CARGO_PROFILE_RELEASE_OPT_LEVEL"] = "s"
            if os.spawnve(os.P_WAIT, argv[0], argv, env):
                raise ValueError("Cargo failed. Check the dependency cache and build output")
            binary = dest+("/debug/" if profile == "dev" else "/"+profile+"/")+name
        else:
            binary = output
            run("/bin/rustc", "--edition=2024", "-C", "linker=gcc", "-C",
                "opt-level="+dict(debug="0", size="s", release="2")[profile],
                src, "-o", binary)
        data = read(binary)
        if not data.startswith(b"\x7fELF\x02\x01"):
            raise ValueError("expected an x86-64 ELF")
        publish(name, OFFICE if office else "local/"+name, "rust-local", [],
                {name: (data, 0o755), name+".build": (("Rust "+profile+"\n").encode(), 0o644)})
    finally:
        if os.path.exists(output):
            os.unlink(output)


def build_local(filename, options):
    # Use an absolute path so the compiler never parses a filename as a flag.
    source = os.path.abspath(filename)
    name, ext = os.path.splitext(os.path.basename(source))
    if not simple(name) or name in ("luma", "berlyxoffice") or ext not in CEXT:
        raise ValueError("use a simple C or C++ filename")
    if not os.path.isfile(source):
        raise ValueError("file not found: "+source)
    port = "local/"+name
    base = os.getcwd()
    tmp = "/tmp/fix-"+os.urandom(5).hex()
    os.mkdir(tmp,0o700)
    try:
        os.chdir(tmp)
        import zlib
        flags = list(options)
        print("Custom build "+port+" "+" ".join(flags), flush=True)
        run("/bin/gcc" if ext==".c" else "/bin/g++", *flags,
            *([] if "-g" in flags else ["-s"]), "-o", "program.out", source)
        data = read("program.out")
        if not data.startswith(b"\x7fELF\x02\x01"):
            raise ValueError("expected a 64-bit ELF")
        elf = b"OBZ1"+len(data).to_bytes(4,"little")+zlib.compress(data,6)[2:-4]
        publish(name, port, "local-1", [], {name:(elf,0o755),
                name+".build":((" ".join(flags)+"\n").encode(),0o644)})
    finally:
        os.chdir(base)
        cleanup(tmp)


def install(port, mode, chain=(), library=False, options=()):
    name = port.split("/")[-1]
    if port in chain:
        raise ValueError("dependency cycle: "+" -> ".join(chain+(port,)))
    if len(chain)>24:
        raise ValueError("dependency chain too deep")
    prior = receipt(name)
    if prior and prior[0]!=port:
        raise ValueError("package name collision: "+port)
    if prior and chain:
        return
    if port == OFFICE:
        if options or library:
            raise ValueError("BerlyxOffice is a compiled Rust port. Use fix install berlyxoffice")
        return install_office(mode)
    if port=="devel/luma":
        if options or library:
            raise ValueError("Luma is a LuaJIT source package")
        if mode!="online":
            return install_lua("/usr/lib/fix/luma.obfix",True)
        tmp="/tmp/luma-"+os.urandom(5).hex()
        try:
            download("luma.obfix",tmp)
            return install_lua(tmp,True)
        finally:
            if os.path.exists(tmp): os.unlink(tmp)
    runtime = runtime_packages().get(port)
    if runtime and mode != "online" and not library and not options:
        print("OB native ELF (bundled musl build): "+port, flush=True)
        return link_runtime(port, runtime)
    if port=="multimedia/mpv":
        raise ValueError("mpv uses Meson. Use 'fix mpv' for the bundled CLI build without source flags.")
    online = mode=="online" or name not in PORTS
    if online and mode=="offline":
        raise ValueError(port+" has no offline source")
    base = os.getcwd()
    tmp = "/tmp/fix-"+os.urandom(5).hex()
    os.mkdir(tmp,0o700)
    try:
        os.chdir(tmp)
        version, checks, recipe = metadata(port, online)
        requirements = [] if name in CURSES else dependencies(recipe)
        if name not in PORTS and any(key in recipe for key in
                ("GNU_CONFIGURE=", "USE_CMAKE", "cmake/build.mk", "meson.build.mk", "meson/build.mk", "USE_LIBTOOL=")):
            raise ValueError(port+" needs a custom build system")
        deps = []
        for path, constraint in requirements:
            dep = path.split("/")[-1]
            print(port+" requires "+path, flush=True)
            install(path, mode, chain+(port,), path+"/buildlink3.mk" in recipe)
            if constraint:
                check_constraint(constraint, receipt(dep)[1])
            if dep not in deps:
                deps.append(dep)
        sources = fetch_sources(port,version,checks,online)
        if options:
            print("Custom build "+port+" "+" ".join(options),flush=True)
        items = build(name,port,version,sources,deps,library or name=="zlib",recipe,options)
        if options:
            items[name+".build"] = ((" ".join(options)+"\n").encode(), 0o644)
        publish(name,port,version,deps,items)
    finally:
        os.chdir(base)
        cleanup(tmp)


def check_constraint(request, version):
    match = re.fullmatch(r"[A-Za-z0-9_.+-]+(>=|<=|==|>|<|=)([0-9.]+)",request)
    if not match:
        raise ValueError("unsupported version constraint: "+request)
    def parts(v):
        return tuple(int(x) for x in v.split("."))
    actual = parts(version.rsplit("-",1)[-1])
    required = parts(match[2])
    if not {">=":actual>=required,"<=":actual<=required,">":actual>required,
            "<":actual<required,"=":actual==required,"==":actual==required}[match[1]]:
        raise ValueError("dependency does not satisfy "+request)


def install_lua(filename,official=False):
    """Build a single gui script from a Luma source archive."""
    import json
    with open(filename, "rb") as stream:
        data = stream.read(LIMIT)
    if len(data) == LIMIT:
        raise ValueError("source package exceeds the OB file limit")
    import _sha2
    verified = _sha2.sha256(data).hexdigest()==read("/usr/lib/fix/luma.sha256").decode()
    if official and not verified:
        raise ValueError("Luma checksum mismatch")
    package = json.loads(data.decode("utf-8"))
    if not isinstance(package,dict) or not isinstance(package.get("modules"),dict):
        raise ValueError("invalid Lua manifest")
    if not all(isinstance(package.get(k),str) for k in ("name","version","main")):
        raise ValueError("missing Lua package fields")
    if package.get("format") != "ob-lua-1":
        raise ValueError("unknown source format")
    name, version = package["name"], package["version"]
    if not simple(name) or len(name) > 40 or not simple(version) or name in PORTS:
        raise ValueError("invalid or reserved package name or version")
    if name=="luma" and not verified:
        raise ValueError("use fixpkg install luma for the trusted IDE")
    if os.path.exists("/bin/"+name) or name in {p.split("/")[-1] for p in runtime_packages()}:
        raise ValueError("command is reserved: "+name)
    chunks = []
    for key, src in sorted(package["modules"].items()):
        if not isinstance(src,str): raise ValueError("expected Lua source")
        if not re.fullmatch(r"[A-Za-z_]\w*(\.[A-Za-z_]\w*)*", key, re.ASCII):
            raise ValueError("invalid module name")
        chunks.extend(['package.preload["' + key + '"] = function(...)\n', src, "\nend\n"])
    chunks.append(package["main"])
    bundle = "".join(chunks).encode("utf-8")
    if b"\0" in bundle or b"\x1b" in bundle:
        raise ValueError("only Lua source is supported")
    if len(bundle)>=LIMIT: raise ValueError("Lua bundle too large")
    launcher=("#!/bin/sh\nexec /bin/fixpkg --open-lua "+name+"\n").encode()
    port="devel/luma" if verified else "lua/"+name
    publish(name,port,version,[],{name:(launcher,0o755),name+".lua":(bundle,0o644)})
    print("Run with "+name+" or fixpkg run "+name)


def main(args):
    if args and args[0]=="run" and len(args)>1:
        port = port_path(args[1])
        name = port.split("/")[-1]
        info = receipt(name)
        if not info or info[0]!=port or not info[3]:
            raise ValueError("install "+name+" first")
        if port == OFFICE and len(args)==2:
            os.execv("/bin/fix", ["fix", "--open-lua", "berlyxoffice"])
        command = PREFIX+info[3][0]
        os.execv(command, [command]+args[2:])
    if "--online" in args and "--offline" in args:
        raise ValueError("choose either --online or --offline")
    mode = "online" if "--online" in args else "offline" if "--offline" in args else "auto"
    args = [a for a in args if a not in ("--online","--offline")]
    cmd = args.pop(0) if args else "help"
    cmd = {"add":"install","rm":"remove","ls":"list","find":"search","-h":"help","--help":"help"}.get(cmd,cmd)
    force_build = cmd=="build"
    if force_build:
        cmd="install"
    if cmd not in ("list","search","help","sync","install","remove","run","info"):
        args.insert(0,cmd)
        cmd="install"
    args, options = build_options(args)
    if force_build and not options:
        options = PROFILES["release"]
    if options and (cmd!="install" or not args):
        raise ValueError("use build options with install PORT")
    if cmd=="info" and args:
        name=args[0].split("/")[-1]
        if not simple(name):
            raise ValueError("invalid name")
        info=receipt(name)
        if not info:
            raise ValueError("package is not installed")
        print(info[0]+"  "+info[1])
        runtime = runtime_packages().get(info[0])
        if runtime and runtime[1] == info[1]:
            print("ELF dependencies: "+", ".join(runtime[2]))
        print("Requires " + (" ".join(info[2]) or "no other ports"))
        for leaf in info[3]:
            if leaf==name+".build":
                print("Build flags "+read(PREFIX+leaf).decode().strip())
            else:
                print(PREFIX+leaf)
        return
    if cmd in ("list","search"):
        q = args[0].lower() if args else ""
        seen = set()
        if q in "misc/berlyxoffice rust documents spreadsheets presentations pdf":
            seen.add(OFFICE)
            print(("[+] " if receipt("berlyxoffice") else "[ ] ")+OFFICE+"   Native office suite (online)")
        if q in "devel/luma luajit ide":
            seen.add("devel/luma")
            print(("[+] " if receipt("luma") else "[ ] ")+"devel/luma   LuaJIT IDE (source)")
        for name,(path,desc) in PORTS.items():
            seen.add(path)
            line = path+"   "+desc
            if q in line.lower():
                print(("[+] " if receipt(name) else "[ ] ")+line)
        for path,(exe,version,_) in runtime_packages().items():
            if path not in seen and q in (path+" "+exe).lower():
                seen.add(path)
                print(("[+] " if receipt(path.split("/")[-1]) else "[ ] ")+path+"   "+version+" (bundled)")
        for name,info in installed():
            if info[0] not in seen and q in info[0].lower():
                print("[+] "+info[0]+"   "+info[1])
                seen.add(info[0])
        if q and cmd=="search":
            count=0
            print("NetBSD catalog (build support varies)")
            for line in read(ROOT+"catalog.tsv").decode().splitlines():
                path, _, desc = line.partition("\t")
                if path not in seen and q in line.lower():
                    print(path+"   "+desc[:50])
                    count+=1
                    if count==40:
                        print("Showing first 40 matches. Use a more specific term.")
                        break
        return
    if cmd not in ("install","remove","sync") or (not args and cmd!="sync"):
        print("fix build FILE.rs|PATH/Cargo.toml   (Rust SDK, offline dependencies)")
        print("fix build PORT|FILE.c|FILE.cpp --profile=release|size|debug")
        print("--opt=0|1|2|3|s|g --std=c11 --define=NAME=VALUE --undef=NAME")
        print("--warnings --extra --werror --pedantic --debug --static --frame-pointer")
        print("fix install berlyxoffice   |   fix run berlyxoffice")
        print("fixpkg install luma   |   fixpkg install /Home/Counter.obfix")
        print("fix mpv     fix find mpv     fix run mpv --version     fix rm mpv")
        print("fix ls | info NAME | add NAME... | sync | install PORT --online")
        return
    if os.getuid()!=1000:
        raise ValueError("run as the desktop user")
    if cmd=="sync":
        args=[s.split("#")[0].strip() for s in read("/Home/fix.conf").decode().splitlines()]
        args=[s for s in args if s]
    if not os.path.isdir(PREFIX):
        os.mkdir(PREFIX.rstrip("/"),0o755)
    for token in args:
        if cmd=="sync":
            names,options=build_options(token.split())
            if len(names)!=1:
                raise ValueError("one package per fix.conf line")
            token=names[0]
        if force_build and (token in (OFFICE, "berlyxoffice") or token.endswith(".rs") or
                            os.path.basename(token) == "Cargo.toml"):
            build_rust(token, options)
            continue
        if force_build and token.endswith(CEXT):
            build_local(token, options)
            continue
        if cmd == "install" and token.endswith(".obfix"):
            if options:
                raise ValueError("C flags cannot be used with Lua source")
            install_lua(token)
            continue
        name=token.split("/")[-1]
        if cmd=="remove":
            if "/" in token and (not simple(name) or not receipt(name) or receipt(name)[0]!=token):
                raise ValueError("package path does not match")
            remove(name)
        elif cmd!="sync" or options or not simple(name) or not receipt(name):
            install(port_path(token), mode, options=options)


if __name__=="__main__":
    try:
        main(sys.argv[1:])
    except (OSError,ValueError,KeyError) as error:
        sys.exit("fix: "+str(error))
