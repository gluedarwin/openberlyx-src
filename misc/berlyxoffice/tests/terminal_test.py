"""Drive the native 80-column terminal backend through a pseudo-terminal."""

import os
from pathlib import Path
import pty
import select
import subprocess
import sys
import tempfile
import termios
import time


def read_until(fd, token):
    data = b""
    deadline = time.monotonic() + 12
    while time.monotonic() < deadline:
        if select.select([fd], [], [], 0.1)[0]:
            data += os.read(fd, 8192)
            if token in data:
                return data
    raise AssertionError((token, data[-640:]))


def check(path, home):
    master, client = pty.openpty()
    try:
        termios.tcsetwinsize(client, (20, 80))
        saved = termios.tcgetattr(client)
        env = dict(os.environ, HOME=home, XDG_CONFIG_HOME=home, LANG="en_US.UTF-8")
        Path(home, "total.csv").write_text("14,28\n")
        proc = subprocess.Popen(
            [path, "tui", "total.csv"],
            cwd=home,
            env=env,
            stdin=client,
            stdout=client,
            stderr=client,
        )
        try:
            read_until(master, b"\x1b[20;1H")
            assert not (termios.tcgetattr(client)[3] & termios.ICANON)
            os.write(master, b"`")
            read_until(master, b"Ctrl+S")
            os.write(master, b"\x1b")
            time.sleep(0.2)
            os.write(master, b"\x11")
            assert proc.wait(timeout=8) == 0
            assert termios.tcgetattr(client) == saved
        finally:
            if proc.poll() is None:
                proc.terminate()
                proc.wait(timeout=3)
    finally:
        os.close(master)
        os.close(client)
    print("PASS terminal startup, file menu, exit and terminal restoration")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        check(Path(sys.argv[1]).resolve(), tmp)
