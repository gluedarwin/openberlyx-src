"""Console authentication, permission boundaries and both binary views."""
import time
from boot import boot, setup, enroll, elevate


def check(vm, cmd, expected, password=None):
    before = len(vm.log())
    if password:
        elevate(vm, cmd, password)
    else:
        vm.type(cmd)
    vm.wait(lambda: "ELF exit" in vm.log()[before:], 15)
    result = vm.log()[before:].split("\n", 1)[-1]
    assert expected in result, (cmd, result)


with boot(None) as vm:
    setup(vm)
    vm.key("f2")
    vm.expect("Open Terminal")
    time.sleep(.7)
    enroll(vm)
    check(vm, "dosu id", "Authentication failed", "incorrect")
    check(vm, "id", "uid=1000")
    check(vm, "touch /etc/blocked", "Permission denied")
    check(vm, "cat /etc/shadow", "Permission denied")
    check(vm, "dosu touch /etc/allowed", "ELF exit 0", "samplepass")
    check(vm, "su -c 'id'", "uid=0", "samplepass")
    check(vm, "sh -c 'dosu id'", "uid=0", "samplepass")
    check(vm, "sh -c 'dosu id'", "Authentication failed", "incorrect")
    check(vm, "id", "uid=1000")
    check(vm, "rm -f /etc/allowed", "Permission denied")
    check(vm, "touch normal", "ELF exit 0")
    check(vm, "ls /usr/bin | grep dosu", "dosu")
    check(vm, "ls /bin | grep busybox", "busybox")
    vm.type("cd /usr/bin")
    check(vm, "ls -l busybox", "root")
    check(vm, "/usr/bin/id", "uid=1000")
    vm.type("history")
    assert "samplepass" not in vm.log() and "incorrect" not in vm.log()
    print("PASS authentication, UID reset, protected writes, both binary directories")
