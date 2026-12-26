"""Exercise the in-guest compiler, Store, persistence and process controls."""
from boot import boot, setup, blank
import time
from pathlib import Path
from tempfile import TemporaryDirectory


def run(vm, command, output="ELF exit 0", timeout=180):
    start = len(vm.log())
    vm.type(command)
    vm.wait(lambda: "ELF exit" in vm.log()[start:], timeout)
    result = vm.log()[start:].split("\n", 1)[-1]
    assert output in result and "ELF exit 0" in result, result


with boot(None,cpu="max,-svm,-vmx") as vm:
    vm.expect("Virtualization: Unavailable")
    print("PASS boot with both virtualization extensions disabled",flush=True)

with TemporaryDirectory(dir="build") as tmp:
    disk = Path(tmp).resolve() / "blank.raw"
    blank(disk)
    with boot(disk) as vm:
        setup(vm)
        vm.key("f4")
        vm.expect("LuaJIT window")
        time.sleep(1)
        vm.click(552, 484)
        time.sleep(.4)
        vm.click(1140, 640)
        vm.expect("Installed figlet-2.2.5", 240)
        vm.expect("ELF exit 0")
        run(vm, "fix install textproc/par", "Installed Par-1.53.0")
        run(vm, "python3 --version", "Python 3.12")
        run(vm, "echo 'One two three four five' | par w10", "One two\nthree four")
        run(vm, "obtop -b -n 1", "Storage")
        vm.type("obtop")
        vm.expect("Terminal raw mode")
        time.sleep(1)
        vm.key("m")
        vm.key("v")
        vm.key("q")
        vm.wait(lambda: vm.log().count("ELF exit 0") == 6)
        vm.type("taskmng")
        vm.expect("Open Task Manager")
        vm.key("f2")
        time.sleep(.9)
        vm.type("sleep 90")
        vm.key("meta_l", "esc")
        vm.wait(lambda: vm.log().count("Open Task Manager") >= 2)
        time.sleep(.9)
        vm.click(533, 454)
        vm.click(1382, 811)
        time.sleep(.4)
        assert "Terminated PID" not in vm.log()
        vm.click(1382, 811)
        vm.expect("Terminated PID 100", 5)
        vm.expect("ELF exit 137", 5)
        print("PASS native fix, Store, task list, protection prompt and termination", flush=True)
        vm.key("f9")
        vm.expect("Installer ready")
        time.sleep(1)
        vm.click(1214, 286)
        vm.click(547, 425)
        vm.click(1365, 286)
        vm.click(1328, 409)
        vm.click(1060, 286)
        time.sleep(.5)
        vm.click(560, 599)
        vm.expect("Installer confirm ready", 5)
        time.sleep(.9)
        vm.click(560, 613)
        vm.expect("Install complete", 300)
    with boot(disk, cd=False) as vm:
        vm.key("f2")
        vm.expect("Open Terminal")
        time.sleep(.9)
        run(vm, "figlet OB", "___")
        run(vm, "fix list", "[+] textproc/par")
        run(vm, "fix remove par", "Removed par")
        run(vm, "fix list", "[ ] textproc/par")
        run(vm, "ls /Ports", "tasks")
        print("PASS persistent pkgsrc executables, removal and installer package options")
