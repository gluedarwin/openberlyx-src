"""Exercise the stock guest package manager's transactions in a temporary prefix."""

import os
from pathlib import Path
import runpy
import sys
import tempfile

root = Path(sys.argv[1]).resolve()
port = Path(sys.argv[2]).resolve()
recipe = runpy.run_path(str(port / "install.py"))
# One globals dictionary is required because publish, remove and receipt
# resolve each other in the module where OpenBerlyx defined them.
fix = runpy.run_path(str(root / "fix/native.py"))["publish"].__globals__
name = "berlyxoffice"
with tempfile.TemporaryDirectory() as t:
    prefix = Path(t) / "fix"
    fix["PREFIX"] = str(prefix) + "/"

    def fetch(item):
        return (port / item).read_bytes()

    def install():
        recipe["install"](fix, fetch)

    install()
    expected = {n for n, _, _ in recipe["MANIFEST"]}
    path, version, deps, owned = fix["receipt"](name)
    assert path == "misc/berlyxoffice" and not deps and owned[0] == name
    assert set(owned) == expected and os.access(prefix / name, os.X_OK)
    assert sum(size >= 32768 for _, size, _ in recipe["MANIFEST"]) <= 32
    for n in owned:
        assert (prefix / n).read_bytes() == fetch(n)
    # No writes if a transfer was corrupt.
    try:
        recipe["install"](fix, lambda n: fetch(n)[:-1])
        raise AssertionError("bad length accepted")
    except ValueError:
        pass

    def corrupt(name):
        data = fetch(name)
        return bytes([data[0] ^ 1]) + data[1:]

    try:
        recipe["install"](fix, corrupt)
        raise AssertionError("bad digest accepted")
    except ValueError:
        pass
    # Simulate a disk failure part way through replacing an existing install.
    real_rename = os.rename

    def fail_once(a, b):
        if b == str(prefix / "office.lua") and a.endswith("/office.lua"):
            raise OSError("injected failure")
        real_rename(a, b)

    try:
        os.rename = fail_once
        try:
            install()
            raise AssertionError("failure ignored")
        except OSError as exc:
            assert str(exc) == "injected failure"
    finally:
        os.rename = real_rename
    assert fix["receipt"](name)[1] == version
    assert all((prefix / n).read_bytes() == fetch(n) for n in owned)
    user_file = prefix / "personal.txt"
    user_file.write_text("preserve")
    # The OS embeds this table in the SDK. Resolve the same bytes from the checkout.
    read_file = fix["read"]
    fix["read"] = lambda key: ((root / "vendor/ports/ports.tsv").read_bytes()
                               if key == "/usr/lib/fix/ports.tsv" else read_file(key))
    fix["main"](["list", name])
    fix["remove"](name)
    assert list(prefix.iterdir()) == [user_file]
    # A name collision cannot replace a foreign file.
    (prefix / name).write_text("unrelated")
    try:
        install()
        raise AssertionError("foreign file overwritten")
    except ValueError:
        assert (prefix / name).read_text() == "unrelated"
print("PASS guest fixpkg registration, ownership, integrity, rollback and removal")
