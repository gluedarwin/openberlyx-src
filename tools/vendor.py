"""Build a freestanding static library from the checked-in upstream archives."""
import concurrent.futures
import hashlib
from pathlib import Path
import subprocess as sp
import tarfile
import os

out = Path('build/native')
dep = out / 'deps'
dep.mkdir(parents=True,exist_ok=True)
for line in Path("vendor/SHA256SUMS").read_text().splitlines():
    checksum, name = line.split()
    path = Path("vendor")/name
    if hashlib.sha256(path.read_bytes()).hexdigest() != checksum:
        raise RuntimeError(name)
    with tarfile.open(path) as tar:
        tar.extractall(dep, filter='data')

lw = dep/'lwip-2.2.1/src'
br = dep/'bearssl-0.6'
src = list((lw/'core').glob('*.c')) + list((lw/'core/ipv4').glob('*.c'))+list((lw/'core/ipv6').glob('*.c'))+[lw/'netif/ethernet.c']
src += list((br/'src').glob('*/*.c'))
flags = ['-I.', '-ffreestanding','-O2','-ffunction-sections','-fdata-sections','-mno-red-zone',
         '-fno-stack-protector','-fno-pie','-fno-builtin','-fno-asynchronous-unwind-tables',
         '-Inet','-I'+str(lw/'include'),'-I'+str(br/'inc'),'-I'+str(br/'src'),'-DZ_SOLO',
         '-DBR_USE_UNIX_TIME=0','-DBR_USE_URANDOM=0','-DBR_RDRAND=0','-DBR_AES_X86NI=0','-DBR_SSE2=0']
def compile_item(path):
    obj=dep/('_'.join(path.relative_to(dep).parts)+'.o')
    if obj.exists() and obj.stat().st_mtime > max(Path(f).stat().st_mtime for f in ("net/lwipopts.h","net/arch/cc.h","tools/vendor.py","vendor/SHA256SUMS")): return str(obj)
    extra=[]
    sp.run([os.environ.get('CC','gcc'),*flags,*extra,'-c',str(path),'-o',str(obj)],check=True)
    return str(obj)
with concurrent.futures.ThreadPoolExecutor(max_workers=6) as pool:
    # Keep the tested link order in both clean and incremental builds.
    ordered = sorted(src, key=str)
    objects = list(pool.map(compile_item, ordered))
# Updating an existing archive in place retains old member positions.
archive = out / "native.a.new"
archive.unlink(missing_ok=True)
sp.run(["ar", "rcs", str(archive), *objects], check=True)
archive.replace(out / "native.a")
