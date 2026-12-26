"""Exercise GRUB/OVMF twice and verify that adding the EFI partition is reversible."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import boot
from boot import Guest, QEMU

firmware = Path(os.getenv("OVMF_DIR", "/usr/share/OVMF"))
boot.ISO = Path("build/openberlyx-uefi.iso").resolve()


def check(path, image, optical):
    nvram = path / "vars.fd"
    shutil.copyfile(firmware / "OVMF_VARS_4M.fd", nvram)
    args = [QEMU, "-accel", "tcg", "-cpu", "max", "-m", "2048", "-display", "none",
            "-serial", "stdio", "-qmp", f"unix:{path}/qmp,server=on,wait=off",
            "-vga", "std", "-nic", "none", "-no-reboot",
            "-drive", f"if=pflash,unit=0,readonly=on,format=raw,file={firmware}/OVMF_CODE_4M.fd",
            "-drive", f"if=pflash,unit=1,format=raw,file={nvram}"]
    if optical:
        args += ["-cdrom", str(image), "-boot", "d"]
    else:
        args += ["-drive", f"file={image},format=raw,if=none,id=ob",
                 "-device", "ide-hd,drive=ob,bus=ide.0,unit=0,serial=OPENBERLYX-VM"]
    with (path/"output").open("wb") as log:
        vm = subprocess.Popen(args, stdout=log, stderr=subprocess.STDOUT)
        try:
            guest = Guest(path, vm)
            guest.expect("GOP framebuffer 1920 x 1080")
            guest.expect("Live session" if optical else "OpenBerlyx volume")
            guest.screen()
            if optical:
                boot.setup(guest)
            guest.key("f2")
            guest.expect("Open Terminal")
            guest.type("busybox echo uefi")
            guest.expect("\nuefi\n")
            guest.key("f4")
            guest.expect("LuaJIT window")
            guest.stream.close()
            guest.sock.close()
            print("PASS OVMF GOP and terminal from", "ISO" if optical else "IDE", flush=True)
        finally:
            vm.terminate()
            vm.wait(10)


with tempfile.TemporaryDirectory(dir="build") as tmp:
    root = Path(tmp).resolve()
    disk, dual, restored = (root/name for name in ("bios.raw", "dual.raw", "restored.raw"))
    boot.blank(disk)
    with boot.boot(disk) as vm:
        boot.setup(vm)
        boot.install(vm)
    script = ["python3", "tools/disks.py"]
    subprocess.run([*script, "--input", disk, "--output", dual, "--efi", "build/efi.img"],check=True)
    subprocess.run([*script, "--input", dual, "--output", restored, "--remove-efi"],check=True)
    assert restored.read_bytes() == disk.read_bytes()
    print("PASS BIOS installation and EFI partition round trip",flush=True)
    check(root, boot.ISO, True)
    check(root, dual, False)
