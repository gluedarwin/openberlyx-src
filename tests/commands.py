"""Operation-level smoke tests. Every group runs in a new disposable OB VM."""
import os
import shlex
import re
import sys
import subprocess
from pathlib import Path
import tempfile
import time
import boot

groups = {}
def group(name, script):
    groups[name]=[line for line in script.splitlines() if line]

group("files",r"""
touch start
chmod 600 start && [ "$(stat -c %a start)" = 600 ]
chown 1000 start
chgrp 1000 start
chattr +i start && ! echo x > start
lsattr start | grep -q i && chattr -i start
cp note other && cmp note other
mkdir sub
mv other sub/other && cmp note sub/other
ln -s note sym && [ "$(readlink sym)" = note ]
realpath sym | grep -q /Home/note
link note hard && echo next >> hard && grep -q next note
unlink hard && [ "$(stat -c %h note)" = 1 ]
rm sub/other
rmdir sub
mktemp | grep /tmp
fallocate -l 8000 data && test "$(wc -c < data)" -eq 8000
truncate -s 30 data && test "$(wc -c < data)" -eq 30
flock data echo locked
fsync data
sync
shred -n 1 -u data && test ! -f data
install -m 755 note copy && [ -x copy ]
mkfifo fifo && test -p fifo
echo message > fifo & cat fifo | grep message
find . -name note | grep note
file note
du -s .
df
ls -al
pwd
stat note
dd if=note of=block bs=4 count=1 && [ "$(wc -c < block)" -eq 4 ]
""")
group("text",r"""
[ -r note ]
[[ -s note ]]
cat note
echo hi
basename /Home/sample
dirname /Home/sample
awk '{print $1}' note
grep sample note
egrep 's.mple' note
fgrep 'sample' note
sed 's/sample/item/g' note
sort note | uniq
head note
tail note
tac note
cut -c1 note
rev note
fold -w2 note
expand note
tr a-z A-Z < note
nl note
wc note
paste note note
join note note
comm note note
tee copy < note && cmp copy note
diff copy note
xargs echo < note
unix2dos < note > dos && test "$(wc -c < dos)" -eq 8
dos2unix < dos > unix && cmp unix note
iconv -f UTF-8 -t UTF-8 note
strings note
xxd note
hd note
od note
hexdump note
split -b3 note && test -f xaa
shuf note
printf '4*5\n' | bc | grep 20
expr 4 + 2
factor 100
seq 5
echo ok | more
less < note > out && cmp out note
yes ok | head -n 1
printf 'one\n' > before && printf '%s\n' '--- before' '+++ before' '@@ -1 +1 @@' '-one' '+two' | patch && grep two before
""")
group("archives",r"""
base32 note > a32 && base32 -d a32 > d32 && cmp note d32
base64 note > a64 && base64 -d a64 > d64 && cmp note d64
cksum note
md5sum note
sha1sum note
sha256sum note
sha3sum note
sha512sum note
gzip -c note > file.gz && zcat file.gz > g && cmp note g
gunzip -c file.gz > temp && cmp note temp
bzip2 -c note > file.bz2 && bzcat file.bz2 > b && cmp note b
bunzip2 -c file.bz2 > temp && cmp note temp
xz note && xzcat note.xz > x && cmp note x
unxz -c note.xz > temp && cmp note temp
zstd note && zstdcat note.zst > z && cmp note z
unzstd -c note.zst > temp && cmp note temp
zip file.zip note && unzip -p file.zip note > u && cmp note u
tar -cf file.tar note && tar -tf file.tar | grep note
echo note | cpio -o -H newc > file.cpio && cpio -t < file.cpio | grep note
""")
group("system",r"""
env
printenv HOME
groups
id
who | grep console
whoami
logname | grep ob
date
hwclock
uname -a
hostid
hostname
getconf PAGESIZE
sysctl kernel.hostname
dmesg | grep 'Desktop ready'
lsmod
lspci
lsusb
lsblk
mountpoint /
findmnt /
free
iotop
vmstat
ps
pidof sh
pgrep sh
pmap 100
lsof | grep /dev/tty
uptime
nproc
uuidgen
mkpasswd -m sha512 localtest
ulimit -n
prlimit --nofile
stty -a
tty
which sh
rfkill list
""")
group("jobs",r"""
sh -c 'echo ok'
test -f note
true
! false
taskset 1 echo aff
nice -n 5 echo lower
renice 2 -p 100
chrt -p 100
ionice -c 2 -n 4 echo io
setpriv --no-new-privs echo limited
setsid echo session
unshare -u sh -c 'hostname private; hostname' | grep private
hostname | grep openberlyx
nsenter -t 100 -u hostname
time echo timed
sleep 0.1
usleep 50
timeout 3 echo timed
nohup echo hello > nohup.out && grep hello nohup.out
sleep 10 & p=$!; kill $p
sleep 15 & sleep 0.2; pkill sleep
sleep 18 & sleep 0.3; killall sleep
mkdir -p scripts && printf '#!/bin/sh\necho script\n' > scripts/run && chmod +x scripts/run && run-parts scripts | grep script
start-stop-daemon -S -x /bin/echo -- hello
""")
group('net',r"""
ip addr
ifconfig eth0
netstat -i
route
arp -a
ipcalc -n 10.1.2.3/24
ping -c 1 -W 2 127.0.0.1
ping6 -c 1 -W 2 ::1
echo served > index.html
httpd -f -p 127.0.0.1:8080 -h /Home & p=$!; sleep 1; kill -0 $p
wget -T 5 -O result http://127.0.0.1:8080/ && grep served result
printf 'GET / HTTP/1.0\r\n\r\n' | nc -w 4 127.0.0.1 8080 > http && grep served http
kill $p
""")
group('admin',r"""
id -u | grep '^0$'
addgroup artists
adduser -D -G artists guest
id guest | grep artists
echo 'guest:temporary' | chpasswd -c sha512
passwd -l guest
deluser guest && ! id guest
delgroup artists
mknod zero c 1 5 && dd if=zero of=pad bs=16 count=1 && [ "$(wc -c < pad)" -eq 16 ]
mount -t tmpfs tmpfs /mnt && echo ok > /mnt/foo && findmnt /mnt
umount /mnt && test ! -e /mnt/foo
chroot /mnt /bin/pwd
mkswap -L test /dev/ram0
blkid /dev/ram0 | grep swap
findfs LABEL=test
swapon /dev/ram0 && grep /dev/ram0 /proc/swaps
/bin/fixture swap
swapoff /dev/ram0
fallocate -l 16384 backing
losetup /dev/loop0 /Home/backing && losetup -a | grep backing
losetup -d /dev/loop0
printf 'o\nn\np\n1\n2048\n4095\nw\n' | fdisk -u /dev/ram0
partprobe /dev/ram0 && test -b /dev/ram0p1
fdisk -l /dev/ram0 | grep ram0p1
printf hello | dd of=/dev/ram0p1 bs=5 count=1 && dd if=/dev/ram0 bs=512 skip=2048 count=1 | head -c 5 | grep hello
fsfreeze --freeze / && ! echo hi > frozen
fsfreeze --unfreeze / && echo ok > unfrozen
fstrim -v /
echo '* * * * * /bin/true' > schedule && crontab schedule && crontab -l | grep true
""")

group('modules',r"""
depmod -a
modinfo full | grep OpenBerlyx
insmod /lib/modules/5.15.0-ob/full.ko
lsmod | grep full
! echo x > /dev/full
modprobe -r full && test ! -e /dev/full
modprobe full && test -c /dev/full
mkdir subroot && echo switched > subroot/file && switch_root /Home/subroot /bin/cat /file | grep switched
unshare -m sh -c 'mount -t tmpfs none /mnt && mkdir /mnt/old && echo content > /mnt/hello && pivot_root /mnt /mnt/old && cat /hello' | grep content
su ob -c 'id -u' | grep 1000
""")
group('services',r"""
init -q
fsck -n /
ifdown eth0
ifup eth0
udhcpc -i eth0 -q
arping -c 1 -w 3 10.0.2.2
echo hello > f; exec 3<f; fuser f
syslogd -n -L & p=$!; sleep 1; kill -0 $p
logger -t ob hello
sleep 1; logread | grep 'ob: hello'
kill $p
crond -f -l 0 & p=$!; sleep 1; kill -0 $p && kill $p
echo 'interface eth0' > config; echo 'lease_file /var/lib/misc/udhcpd.leases' >> config;touch /var/lib/misc/udhcpd.leases; udhcpd -f config & p=$!; sleep 1; kill -0 $p && kill $p
ntpd -n -l & p=$!; sleep 2; sntp 127.0.0.1 && kill $p
obtop -b -n 1
traceroute -n -q 1 -m 1 -w 2 127.0.0.1
timeout 3 watch -n 1 echo running > watched; grep running watched
clear
reset
/bin/fixture dns & sleep 1; nslookup -type=A test.local 127.0.0.1 | grep 192.0.2.7
/bin/fixture whois & sleep 1; whois -h 127.0.0.1 -p 4343 test.local | grep TEST.LOCAL
""")

def run(name):
    commands=groups[name]
    parts=['echo sample > note']
    for i,cmd in enumerate(commands):
        parts.extend([f'echo begin-{i}',cmd,f'echo case-{i}-$?'])
    parts.append('echo completed')
    with tempfile.TemporaryDirectory(dir="build") as root:
        path=Path(root).resolve()
        src=path/'script'
        src.write_text('\n'.join(parts)+'\n')
        bundle=path/'bundle'
        files = ["/check="+str(src)]
        if name in ('admin','services'):
            cc = shlex.split(os.environ.get("MUSL_CC","musl-gcc"))
            subprocess.run(cc+["-static","-no-pie","-s","tests/fixture.c","-o",path/'fixture'],check=True)
            files.append("/bin/fixture="+str(path/'fixture'))
        subprocess.run(["python3","tools/elfpack.py",bundle,*files],check=True)
        with boot.boot(None,bundle=bundle) as vm:
            boot.setup(vm)
            vm.key('f2')
            vm.expect("Open Terminal")
            time.sleep(.65)
            if name in ('admin','services','modules'):
                boot.enroll(vm)
                boot.elevate(vm, "su -c 'sh /check'")
            else:
                vm.type("sh /check")
            for i,cmd in enumerate(commands):
                start=f'begin-{i}\n'
                try:
                    vm.wait(lambda: re.search(f'case-{i}-[0-9]+\n',vm.log()),42)
                except AssertionError:
                    print(vm.log()[-650:])
                    print('HANG',name,i,cmd,flush=True)
                    return False
                output=vm.log().split(start)[-1]
                rc=int(re.search(f'case-{i}-([0-9]+)',output)[1])
                print('FAIL' if rc else 'PASS',name,i,cmd,flush=True)
                if rc:print(output[-550:],flush=True)
            vm.expect('ELF exit',20)
            log=vm.log()
            if os.environ.get('OB_TEST_LOGS'):
                Path(os.environ['OB_TEST_LOGS'],name+'.txt').write_text(log)
            return 'completed' in log and 'ELF exit 0' in log and not re.search(r'case-\d+-[1-9]',log)
if __name__=='__main__':
    ok=[run(k) for k in (sys.argv[1:] or groups)]
    sys.exit(not all(ok))
