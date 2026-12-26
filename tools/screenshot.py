"""Export the last guest screenshot from a stopped native VM disk."""
from pathlib import Path
import struct, sys, zlib
from PIL import Image

with Path(sys.argv[1]).open("rb") as f:
    f.seek(96*1024*1024)
    magic,w,h,checksum=struct.unpack("<4sIII",f.read(16))
    if magic!=b"OBS1" or not 0<w<=1920 or not 0<h<=1080:
        raise SystemExit("No supported capture")
    f.seek(96*1024*1024+512)
    pixels=f.read(w*h*4)
    if len(pixels)!=w*h*4 or zlib.adler32(pixels)!=checksum:
        raise SystemExit("Incomplete capture")
    Image.frombytes("RGB",(w,h),pixels,"raw","BGRX").save(sys.argv[2])
