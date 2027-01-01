"""Test OB multi-bank data including sparse gaps, interleaved allocation and a cold boot."""
from pathlib import Path
from tempfile import TemporaryDirectory
from boot import blank, boot, install, setup
import time

def terminal(vm):
    vm.key("f2")
    vm.expect("Open Terminal")
    time.sleep(.6)

def command(vm, line, expected="ELF exit 0"):
    start = len(vm.log())
    vm.type(line)
    vm.wait(lambda: "ELF exit " in vm.log()[start:], 180)
    out = vm.log()[start:]
    print(out, flush=True)
    assert expected in out and "ELF exit 0" in out

def validate(vm):
    command(vm, "python3 -c \"f=open('wide','rb');s=f.read();assert len(s)==7340035 and s[:3]==b'abc' and s[3:-3]==bytes(7340029) and s[-3:]==b'xyz'\"")
    command(vm, "wc -c second", "4194304")

with TemporaryDirectory(dir="build") as tmp:
    disk = Path(tmp).resolve()/"large.raw"
    blank(disk)
    with boot(disk) as vm:
        setup(vm)
        terminal(vm)
        command(vm, "printf abc > wide")
        command(vm, "truncate -s 2097152 wide")
        command(vm, "dd if=/dev/zero of=second bs=1M count=4")
        command(vm, "truncate -s 7340032 wide")
        command(vm, "printf xyz >> wide")
        validate(vm)
        install(vm)
    with boot(disk, cd=False) as vm:
        vm.expect("OpenBerlyx volume")
        terminal(vm)
        validate(vm)
        command(vm, "truncate -s 3145728 second")
        command(vm, "wc -c second", "3145728")
    with boot(disk, cd=False) as vm:
        vm.expect("OpenBerlyx volume")
        terminal(vm)
        command(vm, "wc -c second", "3145728")
        print("PASS multi-bank installation and persistent resize")
