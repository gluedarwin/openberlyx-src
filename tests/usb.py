"""Use only freshly formatted, disposable media images attached via OHCI."""
from boot import Guest, QEMU, ISO, setup
from pathlib import Path
import tempfile, time, subprocess, sys, wave, struct

def check(fs):
    with tempfile.TemporaryDirectory(dir="build") as root:
        p=Path(root).resolve()
        raw=p/'media.raw'
        with raw.open('xb') as f:f.truncate({'xfs':400,'fat32':128}.get(fs,32)<<20)
        if fs=='xfs':
            (p/'blank').write_bytes(b'0'*len(b'media-roundtrip\n'))
            (p/'proto').write_text(f"boot\n0 0\nd--755 0 0\nobtest.txt ---644 0 0 {p}/blank\n$\n")
        formats={'fat16':['mformat','-i',raw,'::'],'fat32':['mformat','-F','-i',raw,'::'],
                 'ext4':['mkfs.ext4','-q','-F','-O','^metadata_csum_seed,^orphan_file',raw],
                 'xfs':['mkfs.xfs','-m','reflink=0','-p',p/'proto',raw],
                 'exfat':['mkfs.exfat',raw]}
        subprocess.run(formats['ext4' if fs=='mbr' else fs],check=True)
        if fs=='mbr':
            part=raw.read_bytes()
            with raw.open('wb') as out:
                mbr=bytearray(512)
                mbr[450]=0x83
                struct.pack_into('<II',mbr,454,2048,len(part)//512)
                mbr[510:]=bytes([85,170])
                out.write(mbr)
                out.seek(2048*512)
                out.write(part)
        script=p/'script'
        script.write_text('''set -e
lsusb
lsblk
echo media-roundtrip > sample
drive put sample /obtest.txt
drive ls /
drive get /obtest.txt verify
cmp sample verify
echo roundtrip-ok
'''.replace('lsblk','partprobe /dev/sda && test -b /dev/sda1 && lsblk' if fs=='mbr' else 'lsblk').replace('drive put','drive replace' if fs=='xfs' else 'drive put'))
        subprocess.run(['python3','tools/elfpack.py',p/'bundle','/test='+str(script)],check=True)
        args=[QEMU,'-accel','tcg','-cpu','max','-m','1024','-display','none','-serial','stdio',
              '-qmp',f'unix:{p}/qmp,server=on,wait=off','-vga','std','-nic','none','-cdrom',str(ISO),
              '-boot','d','-device','pci-ohci,id=ohci,num-ports=6','-device','usb-kbd,bus=ohci.0',
              '-device','usb-mouse,bus=ohci.0','-drive',f'if=none,id=stick,format=raw,file={raw}',
              '-device','usb-storage,bus=ohci.0,drive=stick','-fw_cfg',f'name=opt/ob/elf,file={p}/bundle']
        wav=p/'tone.wav'
        args+=['-audiodev',f'wav,id=snd,path={wav}','-device','AC97,audiodev=snd']
        with (p/'output').open('wb') as log:
            q=subprocess.Popen(args,stdout=log,stderr=subprocess.STDOUT)
            try:
                vm=Guest(p,q)
                setup(vm)
                time.sleep(.5)
                region=(920,510,1080,860)
                before=vm.screen().crop(region)
                vm.command('input-send-event',events=[{'type':'rel','data':{'axis':'x','value':60}}])
                time.sleep(.3)
                assert before.tobytes()!=vm.screen().crop(region).tobytes(),'Mouse did not move'
                vm.key('f2')
                vm.expect('Open Terminal')
                time.sleep(.8)
                vm.type('beep')
                vm.expect('AC97 tone')
                time.sleep(.7)
                from boot import enroll, elevate
                enroll(vm)
                elevate(vm, "su -c 'sh /test'")
                vm.wait(lambda:vm.log().count('ELF exit') >= 2,60)
                assert 'roundtrip-ok' in vm.log()
                if fs=='mbr':assert 'sda1' in vm.log()
                assert vm.log().count('Bus 001 Device')>=3
            finally:
                q.terminate()
                q.wait()
                print((p/'output').read_text()[-1250:])
        with wave.open(str(wav)) as captured:
            assert len(set(captured.readframes(captured.getnframes())))>12
        if fs=='ext4':
            subprocess.run(['e2fsck','-fn',raw],check=True)
        print('PASS USB',fs,flush=True)
for fs in sys.argv[1:] or ['fat16','fat32','exfat','ext4','xfs','mbr']:
    check(fs)
