"""Run the stock OS test harness with an ephemeral VM and our local package."""

import functools
import http.server
import os
from pathlib import Path
import sys
import threading
import time

dist = Path(__file__).resolve().parents[1] / "dist"
os.chdir(Path(sys.argv[1]).resolve())
sys.path.insert(0, str(Path("tests").resolve()))
import boot

# TCG cold boot includes decompression of the entire stock SDK.
original_wait = boot.Guest.wait


def slow_wait(self, test, timeout=75):
    return original_wait(self, test, timeout * 4)


boot.Guest.wait = slow_wait
command = boot.Guest.command


def qmp(self, *args, **kwargs):
    self.sock.settimeout(120)
    return command(self, *args, **kwargs)


boot.Guest.command = qmp


def check(vm):
    boot.setup(vm)
    vm.key("f2")
    vm.expect("Open Terminal")
    time.sleep(0.6)

    def run(line, marker, limit=75):
        start = len(vm.log())
        print("Guest $", line, flush=True)
        vm.type(line)
        vm.wait(lambda: "ELF exit " in vm.log()[start:], limit)
        output = vm.log()[start:]
        print(output.rstrip(), flush=True)
        assert marker in output and "ELF exit 0," in output
        time.sleep(0.5)

    run("python3 -I -S /install.py", "Installed BerlyxOffice-", 360)
    run("fixpkg info berlyxoffice", "misc/berlyxoffice  BerlyxOffice")
    run("fixpkg run misc/berlyxoffice --version", "berlyxoffice 1.1.0")
    run("berlyxoffice eval 41+1", "\n42\n")
    vm.type("gui /Home/.fix/office.lua")
    vm.expect("Open LuaJIT")
    vm.wait(lambda: "LuaJIT window" in vm.log() or "Script " in vm.log())
    for _ in range(120):
        log = vm.log()
        if "BerlyxOffice ready (" in log or "Script " in log or "fault " in log:
            break
        vm.key("spc")
        time.sleep(0.55)
    time.sleep(1)
    print(vm.log().split("Open LuaJIT")[-1], flush=True)
    assert "BerlyxOffice ready (" in vm.log() and "Script did not" not in vm.log()
    print("PASS install, package lookup, CLI and first GUI frame", flush=True)
    if os.getenv("OB_INTERACTIVE") == "1":
        from PIL import ImageChops

        # The stock harness opens a clean 1920 x 1080 desktop. On that
        # desktop the first tile opens the word processor.
        home = vm.screen()
        home.save(dist / "guest-home.png")
        vm.click(510, 569)
        time.sleep(2)
        document = vm.screen()
        document.save(dist / "guest-document.png")
        assert (
            ImageChops.difference(home, document).crop((440, 280, 1440, 760)).getbbox()
        )
        vm.type("Sample", enter=False)
        time.sleep(2)
        edited = vm.screen()
        assert (
            ImageChops.difference(document, edited)
            .crop((440, 400, 1440, 800))
            .getbbox()
        )
        assert (
            vm.log().count("BerlyxOffice ready (") == 1 and "ELF fault" not in vm.log()
        )
        print("PASS document opened and canvas changed after typing")


handler = functools.partial(
    http.server.SimpleHTTPRequestHandler, directory=str(dist / "port")
)
with http.server.ThreadingHTTPServer(("127.0.0.1", 8743), handler) as http:
    threading.Thread(target=http.serve_forever, daemon=True).start()
    with boot.boot(
        None,
        bundle=dist / "office.ob",
        local=True,
        cd=False,
        devices=["-kernel", "build/native/multiboot.elf"]
        + (["-icount", "shift=0,sleep=off"] if os.getenv("OB_ICOUNT") == "1" else []),
    ) as vm:
        try:
            check(vm)
        finally:
            (dist / "guest.log").write_text(vm.log())
            vm.screen().save(dist / "guest.png")
