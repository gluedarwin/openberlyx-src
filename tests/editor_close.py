"""Exercise native close, cancel, name validation, save and discard through QMP."""
import time
from boot import boot, setup


def editor(vm):
    n = vm.log().count("Open Text Editor")
    vm.key("f3")
    vm.wait(lambda: vm.log().count("Open Text Editor") > n)
    time.sleep(.65)


def closed(vm, count):
    vm.wait(lambda: vm.log().count("Open OpenBerlyx") == count, 5)


with boot(None) as vm:
    setup(vm)
    editor(vm)
    blank = vm.screen().crop((500, 300, 1300, 500))
    vm.type("draft", False)
    vm.click(1460, 190)
    vm.click(788, 604)  # Cancel
    vm.type("one", False)
    vm.click(1460, 190)
    vm.click(1120, 604)  # Save
    vm.click(1120, 604)  # empty name
    assert "Open OpenBerlyx" not in vm.log()
    vm.key("esc")
    vm.type("two", False)
    vm.click(1460, 190)
    vm.click(1120, 604)
    vm.type("close.txt", False)
    vm.click(1120, 604)
    closed(vm, 1)
    print("PASS cancel, blank name, Escape and save on close")

    editor(vm)
    vm.type("new", False)
    vm.click(1460, 190)
    vm.key("ctrl", "s")  # existing filename is prefilled
    vm.key("ret")
    closed(vm, 2)
    editor(vm)
    vm.type("discarded", False)
    vm.click(1460, 190)
    vm.click(977, 604)
    closed(vm, 3)
    editor(vm)
    assert vm.screen().crop((500, 300, 1300, 500)).tobytes() == blank.tobytes()
    vm.click(1460, 190)  # unmodified
    closed(vm, 4)
    print("PASS named save, discard, empty buffer on reopen and clean close")

    editor(vm)
    vm.type("other", False)
    vm.click(1460, 190)
    vm.key("ret")
    vm.type("close.txt")  # must not overwrite the first file
    assert vm.log().count("Open OpenBerlyx") == 4
    vm.key("esc")
    vm.click(1460, 190)
    vm.click(977, 604)
    closed(vm, 5)
    vm.key("f2")
    vm.expect("Open Terminal")
    time.sleep(.6)
    vm.type("cat /Home/Documents/close.txt")
    vm.expect("ELF exit 0")
    assert "draftonetwonew" in vm.log() and "discarded" not in vm.log(), vm.log()
    print("PASS saved bytes, duplicate filename protection and untitled discard")
