"""Build and run programs from source inside OB. Only the read-only SDK is supplied."""
import hashlib
from pathlib import Path
import sys
import time
from boot import boot, setup

sdk = Path(sys.argv[1]).resolve()
assert hashlib.sha256(sdk.read_bytes()).hexdigest() == "3ccf53685f7001a5b715908848198d0d0b97bf63067f696bf67033c5bd3906de"
devices = ["-m", "4096", "-device", f"loader,file={sdk},addr=0x60000000,force-raw=on",
           "-fw_cfg", "name=opt/ob/rust,string=1"]
with boot(None, devices=devices) as vm:
    setup(vm)
    vm.key("f2")
    vm.expect("Open Terminal")
    time.sleep(.7)
    def run(cmd, marker="ELF exit 0"):
        start = len(vm.log())
        vm.type(cmd)
        vm.wait(lambda: "ELF exit" in vm.log()[start:], 500)
        result = vm.log()[start:]
        print(result[-1450:], flush=True)
        assert marker in result and "ELF exit 0," in result
        time.sleep(.45)
    run("rustc --version", "rustc 1.101")
    run("cargo new --vcs none hello", "Creating binary")
    run("fixpkg build hello/Cargo.toml", "Installed rust-local")
    run("fix run hello", "Hello, world!")
    run("fix remove hello")
    run("echo 'fn main(){}' > sample.rs")
    run("fix build sample.rs --profile=size", "Installed rust-local")
    run("fix run sample")
    print("PASS Rust and Cargo through fix on OB")
