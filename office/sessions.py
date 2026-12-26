"""Private per-process mailboxes. Only Focus and Close are accepted."""

import os
import tempfile
import time
from pathlib import Path
from .core import APPS


def sessions():
    # Temp directories survive a manager restart. Ignore stale or foreign entries.
    active = {name: [] for name in APPS}
    for path in Path(tempfile.gettempdir()).glob("berlyxoffice-*-*"):
        name = path.name.split("-")[1]
        if name not in active:
            continue
        try:
            if path.is_symlink() or not path.is_dir():
                continue
            if os.name == "posix" and (
                path.stat().st_uid != os.getuid() or path.stat().st_mode & 0o077
            ):
                continue
            if time.time() - (path / "alive").stat().st_mtime < 5:
                active[name].append(path)
        except OSError:
            continue
    return active


def request(path, command):
    if command not in ("focus", "close"):
        raise ValueError(command)
    try:
        with (path / command).open("xb"):
            pass
    except FileExistsError:
        pass
    except FileNotFoundError:
        pass


def start(name):
    from .shell import Shell

    window = Shell(name)
    with tempfile.TemporaryDirectory(prefix="berlyxoffice-" + name + "-") as d:
        path = Path(d)

        def poll():
            (path / "alive").touch()
            for action in ("focus", "close"):
                try:
                    (path / action).unlink()
                except FileNotFoundError:
                    continue
                window.deiconify()
                window.lift()
                window.focus_force()
                if action == "close" and window.confirm():
                    window.destroy()
                    return
            window.after(500, poll)

        poll()
        window.mainloop()
