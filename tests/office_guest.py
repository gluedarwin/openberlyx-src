"""Install Office from the Store and exercise the project shell on the OB kernel."""

import time
from boot import boot, setup

with boot(None) as vm:
    setup(vm)
    vm.key("f4")
    vm.expect("LuaJIT window")
    time.sleep(0.9)
    for _ in range(2):
        vm.click(1110, 410)
        time.sleep(0.65)
        vm.click(1140, 640)
        time.sleep(0.8)
    vm.expect("Open BerlyxOffice")
    vm.wait(lambda: vm.log().count("LuaJIT window") == 2)
    time.sleep(1)
    for x in [530, 700, 875, 1050, 1220, 1390]:
        vm.click(x, 269)
        time.sleep(0.25)
    vm.click(640, 500)
    time.sleep(0.5)
    vm.type("hello", False)
    time.sleep(0.6)
    vm.click(1428, 412)
    time.sleep(0.7)
    assert ".lua:" not in vm.log()
    vm.key("f2")
    vm.expect("Open Terminal")
    time.sleep(0.9)
    vm.type("cat Documents/Untitled.vizi")
    vm.expect("BO1 vizi")
    vm.expect("6465736372697074696f6e 68656c6c6f")
    print("PASS six workspaces and cross-platform project record")
