"""Boot the guest and exercise normal commands without administrative side effects."""
from pathlib import Path
import tempfile
import subprocess
import time
import boot

SCRIPT = """#!/bin/sh
set -e
echo sample > note
[ -s note ]
[[ -f note ]]
cat note
echo '1 one' > left
echo '1 two' > right
join left right
grep sample note
awk '{print $1}' note
sed 's/sample/result/' note
sort note | uniq
head -n 1 note
tail -n 1 note
wc -c note
tr a-z A-Z < note
base64 note > encoded
base64 -d encoded > decoded
cmp note decoded
base32 note > encoded32
base32 -d encoded32 > decoded32
cmp note decoded32
md5sum note
sha1sum note
sha256sum note
sha512sum note
gzip -c note > text.gz
zcat text.gz > gun
cmp note gun
zip archive.zip note
unzip -p archive.zip note > zipout
cmp note zipout
zstd note
zstdcat note.zst > plain
cmp note plain
xz note
xzcat note.xz > extracted
cmp note extracted
iconv -f UTF-8 -t UTF-8 note > converted
cmp note converted
file archive.zip
echo archives-ok
getconf PAGESIZE
ulimit -n
uuidgen
id
who
whoami
groups
which awk
ps
vmstat
iotop
ip addr
route
lspci
lsblk
df
findmnt
free
find .
ls /bin > apps
grep uuidgen apps
echo utilities-ok
"""

def main():
    with tempfile.TemporaryDirectory(dir="build") as root:
        path=Path(root).resolve()
        src=path/"exercise"
        src.write_text(SCRIPT)
        bundle=path/"bundle"
        subprocess.run(["python3","tools/elfpack.py",bundle,"/exercise="+str(src)],check=True)
        with boot.boot(None,bundle=bundle) as vm:
            boot.setup(vm)
            vm.key('f2')
            vm.expect("Open Terminal")
            time.sleep(.6)
            vm.type("sh /exercise")
            vm.expect("ELF exit",180)
            print(vm.log(),flush=True)
            assert 'utilities-ok' in vm.log() and 'ELF exit 0' in vm.log()
            vm.type('vi edit')
            vm.expect('Terminal raw mode')
            time.sleep(1.5)
            vm.type("iob editor",False)
            time.sleep(.8)
            vm.key("esc")
            time.sleep(.5)
            time.sleep(.5)
            vm.key('shift','semicolon')
            vm.type('wq')
            vm.wait(lambda:vm.log().count("ELF exit 0")>=2)
            vm.type("cat edit")
            vm.expect("\nob editor\n")
            print("PASS command suite and vi save",flush=True)

if __name__=="__main__":
    main()
