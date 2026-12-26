"""Test the interactive console and power controls on isolated, diskless VMs."""
import subprocess
import tempfile
import time
from pathlib import Path

import boot


def check(mode, power):
    with tempfile.TemporaryDirectory(dir="build") as root:
        path = Path(root).resolve()
        # The passwords only exist in the disposable guest account database.
        accounts = path / "accounts"
        accounts.write_text("echo 'root:samplepass' | chpasswd -c sha512\n"
                            "echo 'ob:samplepass' | chpasswd -c sha512\n")
        bundle = path / "bundle"
        subprocess.run(["python3", "tools/elfpack.py", bundle, "/prep="+str(accounts)], check=True)
        with boot.boot(None, bundle=bundle) as vm:
            boot.setup(vm)
            vm.key("f2")
            vm.expect("Open Terminal")
            time.sleep(.8)
            boot.enroll(vm)
            boot.elevate(vm, "su -c 'sh /prep'")
            vm.wait(lambda: vm.log().count("ELF exit 0") >= 2)
            time.sleep(.6)
            boot.elevate(vm, "su -c '"+mode+"'")
            if mode.startswith("getty"):
                vm.expect("Terminal raw mode")
                time.sleep(1)
                vm.type("ob")
            if mode.startswith("login") or mode.startswith("getty"):
                vm.expect("Password:")
                expected = "uid=1000(ob)"
            else:
                vm.expect("Give root password for maintenance")
                expected = "uid=0(root)"
            time.sleep(.6)
            vm.type("samplepass")
            time.sleep(2)
            vm.type("id")
            vm.expect(expected, 8)
            assert "samplepass" not in vm.log()
            vm.type("exit")
            vm.wait(lambda: vm.log().count("ELF exit 0") >= 3)
            time.sleep(.5)
            vm.type(power)
            assert vm.process.wait(8) == 0
            print("PASS", mode, expected, power, flush=True)


if __name__ == "__main__":
    check("login ob", "halt")
    check("getty - 9600", "poweroff")
    check("sulogin", "reboot")
