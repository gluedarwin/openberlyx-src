"""Regression for the old four-tab, twelve-process and 64 MiB barriers."""
from boot import boot, setup, install
from pathlib import Path
import tempfile
import time
import sys


def command(vm, line, expected="ELF exit 0"):
    start = len(vm.log())
    vm.type(line)
    vm.wait(lambda: "ELF exit " in vm.log()[start:], 300)
    out = vm.log()[start:]
    print(out, flush=True)
    assert expected in out and "ELF exit 0" in out


def terminal(vm):
    vm.key("f2")
    vm.expect("Open Terminal")
    time.sleep(.6)


def tabs():
    with boot(None, devices=["-m", "2048"]) as vm:
        setup(vm)
        terminal(vm)
        for i in range(1, 14):
            vm.type("sleep 300")
            vm.expect(f"Console {i-1} PID")
            vm.key("ctrl", "t")
            vm.expect(f"Terminal tab {i+1} of {i+1}")
        command(vm, "obtop -b -n 1", "15 tasks")
        command(vm, "fix search par", "textproc/par")
        print("PASS 14 tabs")


def disk_test():
    with tempfile.TemporaryDirectory(dir="build") as root:
        disk = Path(root).resolve()/"test.raw"
        with disk.open("xb") as f:
            f.truncate(576 << 20)
        options = ["-m", "2048"]
        with boot(disk, devices=options) as vm:
            setup(vm)
            terminal(vm)
            command(vm, "truncate -s 75497472 large")
            command(vm, "printf xyz >> large")
            command(vm, "wc -c large", "75497475")
            install(vm)
        with boot(disk, cd=False, devices=options) as vm:
            vm.expect("OpenBerlyx volume")
            terminal(vm)
            command(vm, "wc -c large", "75497475")
            command(vm, "tail -c 3 large", "xyz")
            print("PASS extended volume after reboot")


if __name__ == "__main__":
    if "disk" in sys.argv:
        disk_test()
    else:
        tabs()
