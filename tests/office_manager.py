"""Run with a display. Isolate session discovery from the user's own editors."""

import os, tempfile, time
from pathlib import Path
from office.core import APPS
from office.manager import Manager
from office.sessions import sessions

with tempfile.TemporaryDirectory() as folder:
    os.environ["TMPDIR"] = os.environ["TEMP"] = os.environ["TMP"] = folder
    tempfile.tempdir = folder
    manager = Manager()
    for name in APPS:
        manager.launch(name)
    children = dict(manager.processes)

    def wait(test):
        until = time.monotonic() + 18
        while not test():
            manager.update()
            assert time.monotonic() < until, sessions()
            time.sleep(0.08)

    try:
        wait(lambda: all(sessions().values()))
        assert len({child.pid for child in children.values()}) == 6
        manager.launch("Chin")
        assert manager.processes == children
        manager.destroy()
        manager = Manager()
        assert all(p.poll() is None for p in children.values())
        manager.close("Nevis")
        wait(lambda: children["Nevis"].poll() is not None)
        assert all(p.poll() is None for name, p in children.items() if name != "Nevis")
        for name in APPS:
            manager.close(name)
        wait(lambda: all(p.poll() == 0 for p in children.values()))
        print(
            "PASS six independent processes, manager restart, focus, individual close and shutdown"
        )
    finally:
        for p in children.values():
            if p.poll() is None:
                p.terminate()
        manager.destroy()
        tempfile.tempdir = None
