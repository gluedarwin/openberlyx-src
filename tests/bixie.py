"""OB guest smoke test. BIXIE_TEST_MODEL=1 additionally runs an installed model."""

import os
import socket
import sys
import time
from pathlib import Path

from boot import boot, setup

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/bixie"))
from bridge import Bridge, thread

local, remote = socket.socketpair()
bridge = Bridge(local)
events = []


def record(line):
    events.append(line)
    Bridge.send(bridge, line)


bridge.send = record
thread(bridge.run)
devices = [
    "-fw_cfg",
    "name=opt/ob/bixie,string=1",
    "-chardev",
    f"socket,id=bixie,fd={remote.fileno()}",
    "-device",
    "isa-serial,index=1,chardev=bixie",
]
with boot(None, devices=devices, pass_fds=(remote.fileno(),)) as vm:
    remote.close()
    setup(vm)
    vm.expect("Bixie local link ready")
    vm.key("meta_l")
    time.sleep(0.75)
    vm.type("bixie")
    vm.expect("Open Bixie", 8)
    time.sleep(0.6)
    vm.type("network status")
    vm.expect("Bixie desktop response", 8)
    vm.key("esc")
    time.sleep(0.4)
    bridge.send("WAKE")
    vm.wait(lambda: vm.log().count("Open Bixie") >= 2, 6)
    bridge.send("HEARD open files")
    vm.expect("Open Files", 5)
    vm.key("f2")
    vm.expect("Open Terminal")
    time.sleep(0.8)
    vm.type("bixie")
    vm.wait(lambda: vm.log().count("Open Bixie") >= 3, 8)
    vm.key("esc")
    time.sleep(0.5)
    vm.click(95, 1045)
    vm.wait(lambda: vm.log().count("Open Bixie") >= 4, 8)
    if os.getenv("BIXIE_TEST_MODEL"):
        vm.click(1066, 534)
        vm.click(1153, 623 + 44 * bridge.current)
        vm.wait(lambda: "DONE Model selected" in events, 90)
        vm.type("What is the capital of France")
        vm.expect("Bixie completion received", 45)
        reply = "".join(s[5:] for s in events if s.startswith("TEXT "))
        assert reply.strip(), events
        print("Local model reply:", reply[:120])
    assert "fault" not in vm.log().lower()
    print("PASS launcher, local controls, wake event, terminal and shelf")
