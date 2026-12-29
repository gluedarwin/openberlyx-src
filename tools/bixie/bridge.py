"""Private socketpair to OB's second serial port. No listening TCP service."""

import os
import re
import shutil
import socket
import subprocess
import sys
import threading

from models import CATALOG, ROOT, Engine, available, download


def thread(target, *args):
    t = threading.Thread(target=target, args=args, daemon=True)
    t.start()
    return t


def networks():
    proc = subprocess.run(
        [
            "nmcli",
            "-t",
            "-e",
            "no",
            "-f",
            "BSSID,SIGNAL,SECURITY,SSID",
            "device",
            "wifi",
            "list",
            "--rescan",
            "yes",
        ],
        text=True,
        capture_output=True,
        timeout=25,
        check=True,
    )
    results = []
    for row in proc.stdout.splitlines():
        bssid = row[:17]
        if not re.fullmatch(r"(?:[a-fA-F0-9]{2}:){5}[a-fA-F0-9]{2}", bssid):
            continue
        fields = row[18:].split(":", 2)
        if len(fields) != 3 or not fields[0].isdigit() or not fields[2]:
            continue
        signal, security, name = fields
        results.append((bssid, f"{name}   ·   {signal}%   {security or 'Open'}"))
    return results[:24]


class Bridge:
    def __init__(self, sock):
        self.sock = sock
        self.lock = threading.Lock()
        self.stop = threading.Event()
        self.mic_stop = threading.Event()
        self.speaking = threading.Event()
        self.voice = os.getenv("OB_VOICE") == "1"
        self.wifi = (
            not os.getenv("OB_OFFLINE")
            and os.getenv("OB_WIFI") == "1"
            and bool(shutil.which("nmcli"))
        )
        self.aps = []
        self.engine = Engine()
        self.job = self.mic = None
        self.current = 1
        try:
            i = int((ROOT / "selected").read_text())
            if 0 <= i < len(CATALOG):
                self.current = i
        except (OSError, ValueError):
            pass

    def send(self, line):
        # One bounded UTF-8 line per event, never interpret an answer as a command.
        line = "".join(" " if ord(c) < 32 else c for c in line)[:450]
        with self.lock:
            self.sock.sendall((line + "\n").encode())

    def ready(self):
        mask = sum(1 << i for i, m in enumerate(CATALOG) if available(m))
        self.send(f"READY {self.current} {mask} {int(self.voice)} {int(self.wifi)}")

    def speak(self, text):
        if not self.voice or not shutil.which("espeak") or self.mic_stop.is_set():
            return
        self.speaking.set()
        try:
            subprocess.run(
                ["espeak", "--stdin"],
                input=text[:850],
                text=True,
                timeout=70,
                check=False,
            )
        finally:
            self.speaking.clear()

    def work(self, cmd, arg):
        try:
            if cmd == "MODEL":
                idx = int(arg)
                if not 0 <= idx < len(CATALOG):
                    raise ValueError("Invalid model")
                if not available(CATALOG[idx]) or self.current == idx:
                    download(CATALOG[idx], self.send_status, self.stop)
                self.engine.unload()
                ROOT.mkdir(mode=0o700, parents=True, exist_ok=True)
                (ROOT / "selected").write_text(str(idx))
                self.current = idx
                self.ready()
                self.send("DONE Model selected")
            elif cmd == "ASK" and arg.strip():
                if not available(CATALOG[self.current]):
                    self.send("ERROR Choose a model to download first.")
                    return
                self.send("STATUS Thinking locally")
                answer = ""
                for part in self.engine.chat(self.current, arg[:380], self.stop):
                    answer += part
                    for i in range(0, len(part), 80):
                        self.send(
                            "TEXT "
                            + part[i : i + 80]
                            .replace("\\", "\\\\")
                            .replace("\n", "\\n")
                        )
                self.send("DONE Ready")
                if self.mic and self.mic.is_alive():
                    thread(self.speak, answer)
            elif cmd == "CLEAR":
                self.engine.history.clear()
                self.send("DONE New conversation")
            elif cmd == "SCAN" and self.wifi:
                self.aps = networks()
                for n, (_, label) in enumerate(self.aps):
                    self.send(f"AP {n} {label}")
                self.send(
                    "NET Select a network" if self.aps else "NET No networks found"
                )
            elif (
                cmd == "JOIN"
                and self.wifi
                and arg.isdecimal()
                and int(arg) < len(self.aps)
            ):
                bssid, label = self.aps[int(arg)]
                self.send("NET Confirm in the host terminal")
                # Credentials never cross the guest channel. Only a scanned BSSID is accepted.
                if (
                    not sys.stdin.isatty()
                    or input(
                        "Join " + ascii(label) + " on this computer? [y/N] "
                    ).lower()
                    != "y"
                ):
                    self.send("NET Connection cancelled")
                    return
                ok = subprocess.run(
                    ["nmcli", "--ask", "device", "wifi", "connect", bssid],
                    timeout=90,
                    check=False,
                )
                self.send(
                    "NET Connected on host"
                    if ok.returncode == 0
                    else "NET Could not connect"
                )
        except InterruptedError:
            self.send("DONE Stopped")
        except Exception as e:  # noqa: BLE001 - keep the VM responsive on backend errors
            msg = "NET " if cmd in ("SCAN", "JOIN") else "ERROR "
            if isinstance(e, ImportError):
                msg += "Install Bixie dependencies on host"
            elif isinstance(e, ValueError):
                msg += str(e)[:120]
            else:
                msg += (
                    type(e).__name__ + " · Check local storage, runtime or connection"
                )
            self.send(msg)

    def send_status(self, text):
        self.send("STATUS " + text)

    def dispatch(self, line):
        cmd, _, arg = line.partition(" ")
        if cmd == "HELLO":
            self.ready()
            if self.voice and self.mic is None:
                self.dispatch("MIC 1")
        elif cmd == "MIC" and self.voice:
            if arg == "0":
                self.mic_stop.set()
                self.send("MIC Off")
            elif arg == "1" and (self.mic is None or not self.mic.is_alive()):
                from speech import listen

                self.mic_stop.clear()
                self.mic = thread(listen, self.send, self.mic_stop, self.speaking)
        elif cmd == "STOP":
            self.stop.set()
        elif cmd == "SAY" and self.voice:
            if self.mic and self.mic.is_alive() and not self.speaking.is_set():
                thread(self.speak, arg)
        elif cmd in ("MODEL", "ASK", "SCAN", "JOIN", "CLEAR"):
            if self.job and self.job.is_alive():
                self.send("NET Busy" if cmd in ("SCAN", "JOIN") else "ERROR Busy")
                return
            self.stop.clear()
            self.job = thread(self.work, cmd, arg)

    def run(self):
        with self.sock.makefile("rb") as stream:
            while line := stream.readline(1024):
                if not line.endswith(b"\n"):
                    break
                self.dispatch(line[:-1].decode("utf-8", "replace"))
        self.stop.set()
        self.mic_stop.set()


def run_vm(args):
    local, remote = socket.socketpair()
    with local, remote:
        args = args + [
            "-fw_cfg",
            "name=opt/ob/bixie,string=1",
            "-chardev",
            f"socket,id=bixie,fd={remote.fileno()}",
            "-device",
            "isa-serial,index=1,chardev=bixie",
        ]
        with subprocess.Popen(args, pass_fds=(remote.fileno(),)) as vm:
            remote.close()
            thread(Bridge(local).run)
            return vm.wait()


if __name__ == "__main__":
    sys.exit(run_vm(sys.argv[1:]))
