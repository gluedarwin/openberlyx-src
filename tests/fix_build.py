"""Build and run real C and C++ programs on an uninstalled OB guest."""
import time
from boot import boot, setup

with boot(None, devices=["-m", "2048"]) as vm:
    setup(vm)
    vm.key("f2")
    vm.expect("Open Terminal")
    time.sleep(.7)

    def command(line, expected, ok=True):
        start = len(vm.log())
        print(line, flush=True)
        vm.type(line)
        vm.wait(lambda: "ELF exit " in vm.log()[start:], 180)
        response = vm.log()[start:]
        assert expected in response and ("ELF exit 0," in response) == ok, response
        print("PASS", expected, flush=True)

    for filename, standard in (("custom.c", "c11"), ("sample.cpp", "c++17")):
        name = filename.split(".")[0]
        command("echo 'int main(){return VALUE;}' > "+filename, "ELF exit 0")
        command(f"fix build {filename} --std={standard} --profile=size --define=VALUE=0",
                "Installed local-1")
        command("fix info "+name, "Build flags -std="+standard+" -Os -DVALUE=0")
        command("fix run "+name, "ELF exit 0")
        command("fix build "+filename+" --profile=invalid", "invalid build option", False)
        command("fixpkg remove "+name, "Removed "+name)
