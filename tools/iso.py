"""Pack the native BIOS loader and the flat kernel into one El Torito file."""
from pathlib import Path
import pycdlib
import sys

out = Path("build/native")
image = pycdlib.PyCdlib()
image.new(interchange_level=3, vol_ident="OPENBERLYX")
boot = out / "boot.bin"
boot.write_bytes((out / "cd.bin").read_bytes() + (out / "kernel.bin").read_bytes())
image.add_file(str(boot), "/BOOT.BIN;1")
image.add_eltorito("/BOOT.BIN;1", bootcatfile="/BOOT.CAT;1",
                   boot_load_size=4, boot_info_table=True)
if "--efi" in sys.argv:
    image.add_file("build/efi.img", "/UEFI.IMG;1")
    image.add_eltorito("/UEFI.IMG;1", efi=True, boot_load_size=1)
    image.write("build/openberlyx-uefi.iso")
else:
    image.write("build/openberlyx-native.iso")
image.close()
