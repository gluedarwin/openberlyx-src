"""Exercise the native Network Manager against QEMU's user-mode DHCP server."""
from boot import boot, setup
import time

with boot(None, local=True) as vm:
    setup(vm)
    lease = "DHCP 10.0.2.15 DNS 10.0.2.3"
    vm.expect(lease)
    vm.key("f6")
    vm.expect("Open Network Manager")
    time.sleep(1)
    vm.click(1175, 284)
    vm.expect("DHCP renewal requested", 10)
    time.sleep(1)
    region = (700, 407, 900, 440)
    online = vm.screen().crop(region).tobytes()
    vm.click(1340, 284)
    time.sleep(1)
    assert vm.screen().crop(region).tobytes() != online
    before = vm.log().count(lease)
    vm.click(1175, 284)
    vm.wait(lambda: vm.log().count(lease) > before, 20)
    time.sleep(1)
    assert vm.screen().crop(region).tobytes() == online
    print("PASS DHCP, renewal request, disconnect and reconnect")
