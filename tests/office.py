"""Install Office from the Store and exercise all five tabs on the OB kernel."""
import time
from boot import boot, setup

with boot(None) as vm:
    setup(vm)
    vm.key("f4")
    vm.expect("LuaJIT window")
    time.sleep(.9)
    for _ in range(2):
        vm.click(1110, 410)
        time.sleep(.65)
        vm.click(1140, 640)
        time.sleep(.8)
    vm.expect("Open BerlyxOffice")
    vm.wait(lambda: vm.log().count("LuaJIT window") == 2)
    vm.click(700, 418)
    vm.type("hello world", False)
    vm.click(780, 375)
    time.sleep(.7)
    vm.click(1424, 802)
    time.sleep(.7)
    for x in [1175, 1268, 1358, 1452, 1080]:
        vm.click(x, 250)
        time.sleep(.7)
        if x == 1452:
            vm.click(950, 620)
            time.sleep(.7)
    vm.click(1424, 802)
    time.sleep(.6)
    vm.click(1454, 336)
    time.sleep(.8)
    assert ".lua:" not in vm.log() and "did not yield" not in vm.log(), vm.log()
    vm.key("f2")
    vm.expect("Open Terminal")
    time.sleep(.9)
    vm.type("cat Documents/Untitled.md")
    vm.expect("hello world", 20)
    print("PASS Store install, Office tabs and saved Markdown")
