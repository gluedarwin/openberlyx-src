"""Compile C and C++ on OB, install a port from the Store, reboot and remove it."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import time
from boot import blank, boot, install, setup


def command(vm, line, text, timeout=120, success=True):
    start = len(vm.log())
    vm.type(line)
    vm.wait(lambda: "ELF exit" in vm.log()[start:], timeout)
    result = vm.log()[start:].split("\n", 1)[-1]
    assert text in result and ("ELF exit 0," in result) == success, result


with TemporaryDirectory(dir="build") as tmp:
    root = Path(tmp).resolve()
    disk = root / "fresh.raw"
    blank(disk)
    fixture = root / "compile"
    fixture.write_text("""set -e
echo '#include <stdio.h>' > c.c
echo 'int main(void){puts("Hello from gcc");}' >> c.c
gcc -o chello c.c
./chello
echo '#include <iostream>' > cxx.cpp
echo '#include <vector>' >> cxx.cpp
echo 'int main(){std::vector<int> a{7,5};std::cout<<"G++ result "<<a[0]*a[1]<<std::endl;}' >> cxx.cpp
g++ -std=c++20 -o cpphello cxx.cpp
./cpphello
""")
    bundle = root / "fixtures"
    subprocess.run(["python3","tools/elfpack.py",bundle,"/compile="+str(fixture)],check=True)
    with boot(disk, bundle=bundle) as vm:
        setup(vm)
        vm.key("f2")
        vm.expect("Open Terminal")
        time.sleep(.8)
        command(vm, "sh /compile", "G++ result 35", 240)
        assert "Hello from gcc" in vm.log()
        print("PASS GCC and G++ with C++20 headers and libstdc++", flush=True)
        vm.key("f4")
        vm.expect("LuaJIT window")
        time.sleep(1)
        vm.click(1345,272)
        time.sleep(.3)
        vm.type("pngcheck",False)
        time.sleep(.9)
        vm.click(537,484)
        time.sleep(.4)
        vm.click(1140,640)
        vm.expect("graphics/pngcheck requires devel/zlib",30)
        vm.expect("Installed zlib-",240)
        vm.expect("Installed pngcheck-",160)
        vm.wait(lambda:vm.log().count("ELF exit 0,")>=2)
        command(vm,"fix remove zlib","required by pngcheck",success=False)
        print("PASS Store dependency build and reverse dependency protection",flush=True)
        install(vm)
    with boot(disk,cd=False) as vm:
        vm.key("f2")
        vm.expect("Open Terminal")
        time.sleep(.9)
        command(vm,"sh -c ./cpphello","G++ result 35")
        command(vm,"fix info pngcheck","Requires zlib")
        command(vm,"pngcheck -h","Compiled with zlib 1.3.1")
        command(vm,"fix remove pngcheck zlib","Removed zlib")
        command(vm,"fix list","[ ] graphics/pngcheck")
        print("PASS persisted ELF, large files and removal after reboot")
