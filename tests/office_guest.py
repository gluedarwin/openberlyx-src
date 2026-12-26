"""Install the manager and run six independent applications on the OB kernel."""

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
    # The desktop staggers an existing window when a new one opens.
    names = ["Kesh", "Khoon", "Chin", "Nevis", "Neshoon", "Vizi"]

    def expect_open(name, x, y):
        old = len(vm.log())
        vm.click(x, y)
        vm.wait(lambda: "Open " + name in vm.log()[old:], 12)
        time.sleep(0.65)

    for i, name in enumerate(names):
        x = 1268 - 58 * i
        y = 346 + 87 * i - max(0, min(38 * i, 153))
        expect_open(name, x, y)
        vm.wait(lambda: vm.log().count("LuaJIT window") == 3 + i, 15)
        if name == "Vizi":
            vm.click(640, 440)
            time.sleep(0.5)
            vm.type("hello", False)
            time.sleep(0.5)
        old = len(vm.log())
        vm.key("alt", "tab")
        vm.wait(lambda: "Open BerlyxOffice" in vm.log()[old:], 10)
        time.sleep(0.65)
    assert ".lua:" not in vm.log()
    expect_open("Vizi", 920, 624)
    assert vm.log().count("LuaJIT window") == 8
    vm.click(1428, 340)
    time.sleep(0.7)
    vm.key("f2")
    vm.expect("Open Terminal")
    time.sleep(0.9)
    vm.type("cat Documents/Untitled.vizi")
    vm.expect("6465736372697074696f6e 68656c6c6f", 12)
    print("PASS manager, six simultaneous editor processes, focus and Vizi save")
