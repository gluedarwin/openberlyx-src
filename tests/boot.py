"""Integration tests against a throwaway, file-backed QEMU IDE device only."""
from contextlib import contextmanager
import json
import os
from pathlib import Path
import socket
import subprocess
import tempfile
import time

from PIL import Image

QEMU = os.environ.get('QEMU', 'qemu-system-x86_64')
ISO = Path("build/openberlyx-native.iso").absolute()
TOUCH = "virtio-multitouch-pci" in subprocess.run(
    [QEMU, "-device", "help"], capture_output=True, text=True, check=True).stdout
SIZE = 512 * 1024 * 1024


class Guest:
    def __init__(self, path, process):
        self.process, self.path = process, path
        self.sock = socket.socket(socket.AF_UNIX)
        self.sock.settimeout(10)
        self.wait(lambda: (path / 'qmp').exists())
        self.sock.connect(str(path / 'qmp'))
        self.stream = self.sock.makefile('r')
        self.stream.readline()
        self.command('qmp_capabilities')
        self.expect("Desktop ready")

    def wait(self, test, timeout=75):
        until = time.monotonic() + timeout
        while self.process.poll() is None and time.monotonic() < until:
            if test():
                return
            time.sleep(.05)
        raise AssertionError(self.log())

    def log(self):
        return (self.path / 'output').read_text(errors='replace')

    def expect(self, s, timeout=75):
        self.wait(lambda: s in self.log(), timeout)

    def command(self, name, **args):
        data = {"execute": name, "arguments": args}
        self.sock.sendall(json.dumps(data).encode()+b'\n')
        while True:
            result = json.loads(self.stream.readline())
            if 'event' in result:
                continue
            assert 'error' not in result, result
            return result['return']

    def key(self, *codes):
        seq = []
        for pressed in (True, False):
            for code in codes if pressed else reversed(codes):
                seq.append({'type': 'key', 'data': {'down': pressed,
                            'key': {'type': 'qcode', 'data': code}}})
        self.command("input-send-event", events=seq)
        time.sleep(.065)

    def type(self, line, enter=True):
        mapping = {'"': ('shift', 'apostrophe'), ':': ('shift','semicolon'), '[': ('bracket_left',), ']': ('bracket_right',), ',': ('comma',), '(': ('shift', '9'), ')': ('shift', '0'), ';': ('semicolon',),
                   '{': ('shift', 'bracket_left'), '}': ('shift', 'bracket_right'),
                   '=': ('equal',), '+': ('shift','equal'), '|': ('shift', 'backslash'), "'": ('apostrophe',), '-': ('minus',), ' ': ('spc',), '<': ('shift','comma'), '>': ('shift', 'dot'), '/': ('slash',),
                   '.': ('dot',), '\n': ('ret',)}
        for c in line:
            self.key(*( ("shift",c.lower()) if c.isupper() else mapping.get(c,(c,)) ))
        if enter:
            self.key("ret")
        time.sleep(.12)

    def click(self, x, y, touch=False):
        coords = dict(x=x*32767//1920, y=y*32767//1080)
        if touch:
            def mt(event, axis='x', value=0):
                return {'type': 'mtt', 'data': {'type': event, 'slot': 0, 'tracking-id':
                        -1 if event == 'end' else 45, 'axis': axis, 'value': value}}
            self.command('input-send-event', events=[mt('begin')]+[
                         mt('data', k, v) for k, v in coords.items()])
            time.sleep(.15)
            self.command('input-send-event', events=[mt('end')])
        else:
            self.command('input-send-event', events=[
                {'type': 'abs', 'data': {'axis': k, 'value': v}} for k, v in coords.items()])
            time.sleep(.18)
            for down in (True, False):
                self.command('input-send-event', events=[{'type': 'btn', 'data':
                             {'button': 'left', 'down': down}}])
                time.sleep(.18)
        time.sleep(.35)

    def screen(self, w=1920, h=1080):
        dest = self.path / 'screen.ppm'
        time.sleep(.22)
        self.command('screendump', filename=str(dest.absolute()))
        with Image.open(dest) as img:
            assert img.size == (w, h), img.size
            return img.copy()


@contextmanager
def boot(disk, cd=True, audio=None, bundle=None, local=False, devices=(), cpu="max", pass_fds=()):
    with tempfile.TemporaryDirectory(dir="build") as root:
        path = Path(root)
        args = [QEMU, '-accel', 'tcg', '-cpu', cpu, '-m', '1024', '-display', 'none',
                '-serial', 'stdio', '-qmp', 'unix:'+str(path/'qmp')+',server=on,wait=off',
                '-vga', 'none', '-device', 'VGA,edid=on,xres=1920,yres=1080,refresh_rate=60000', '-nic', 'user,model=rtl8139,restrict=on',
                '-no-reboot']
        args.extend(devices)
        if bundle:
            args += ["-fw_cfg", "name=opt/ob/elf,file="+str(bundle)]
        if local:
            args[args.index("user,model=rtl8139,restrict=on")]="user,model=rtl8139"
        if audio:
            args += ["-audiodev","wav,id=snd,path="+str(audio),"-machine","pcspk-audiodev=snd"]
        if TOUCH:
            args += ['-device', 'virtio-multitouch-pci']
        args += ['-device', 'virtio-tablet-pci']
        if disk:
            args += ['-drive', f'file={disk},format=raw,if=none,id=ob',
                     '-device', 'ide-hd,drive=ob,bus=ide.0,unit=0,serial=OPENBERLYX-VM']
        if cd:
            args += ['-cdrom', str(ISO), '-boot', 'd']
        with (path/'output').open("wb") as log:
            vm = subprocess.Popen(args, stdout=log, stderr=subprocess.STDOUT,pass_fds=pass_fds)
            try:
                guest = Guest(path, vm)
                yield guest
                guest.stream.close()
                guest.sock.close()
            finally:
                vm.terminate()
                vm.wait(10)


def enroll(vm, secret="samplepass"):
    vm.type("su")
    vm.expect("New password:")
    vm.type(secret)
    vm.expect("Retype password:")
    vm.type(secret)
    vm.expect("passwd: password for root changed")
    vm.expect("ELF exit 0")
    assert secret not in vm.log()


def elevate(vm, cmd, secret="samplepass"):
    prompts = vm.log().count("Root password:")
    vm.type(cmd)
    vm.wait(lambda: vm.log().count("Root password:") > prompts)
    vm.type(secret)
    assert secret not in vm.log()


def install(vm):
    vm.key("f9")
    vm.expect("Open Installer")
    vm.expect("Installer ready")
    time.sleep(.8)
    vm.click(560, 599)
    vm.expect("Installer confirm ready")
    time.sleep(1.3)
    vm.click(560, 613)
    vm.expect("Install complete", 300)
    time.sleep(.3)


def blank(path):
    with path.open('xb') as f:
        f.truncate(SIZE)


def setup(vm):
    for _ in range(3):
        vm.key("ret")
        time.sleep(.15)
    vm.expect("Setup complete")


def main():
    import wave
    with tempfile.TemporaryDirectory(dir="build") as root:
        disk = Path(root) / "disk.raw"
        wav = Path(root) / "tone.wav"
        blank(disk)
        with boot(disk,audio=wav) as vm:
            vm.expect("Blank virtual disk")
            vm.expect("DHCP 10.0.2.15")
            setup(vm)
            vm.click(870,1048,touch=TOUCH)
            vm.expect("Open Files")
            vm.click(930,1048)
            vm.expect("Open Terminal")
            vm.expect("LVGL widget display ready")
            vm.click(1728,1048)
            vm.expect("Overlay 514")
            vm.click(1844,1048)
            vm.expect("Overlay 501")
            vm.click(32,1048)
            vm.expect("Overlay 500")
            vm.type("fetch")
            vm.expect("Open Fetch")
            print("PASS shelf, calendar, quick settings and launcher search",flush=True)
            vm.key("f2")
            time.sleep(.45)
            vm.type("mkdir test")
            vm.type("cd test")
            vm.type("pwd")
            vm.expect("/Home/test")
            vm.click(604,183)
            vm.expect("Terminal tab 2 of 2")
            vm.type("cd /")
            vm.key("ctrl","t")
            vm.expect("Terminal tab 3 of 3")
            vm.type("exit")
            vm.type("exit")
            vm.expect("Terminal tab 1 of 1")
            vm.type("pwd")
            vm.wait(lambda:vm.log().count("/Home/test")>=2)
            launches = vm.log().count("Overlay 500")
            vm.key("meta_l")
            vm.wait(lambda:vm.log().count("Overlay 500")>launches)
            vm.key("esc")
            vm.key("meta_l","spc")
            vm.wait(lambda:vm.log().count("Overlay 500")>launches+1)
            vm.key("esc")
            vm.key("meta_l","esc")
            vm.expect("Open Task Manager")
            terminals = vm.log().count("Open Terminal")
            vm.key("alt","tab")
            vm.wait(lambda:vm.log().count("Open Terminal")>terminals)
            print("PASS independent terminal tabs, exit, Super shortcuts",flush=True)
            vm.type("echo ", False)
            vm.key("alt", "shift")
            vm.type("sghl", False)
            vm.key("shift", "alt")
            done=vm.log().count("ELF exit")
            vm.type(" > note")
            vm.wait(lambda:vm.log().count("ELF exit")>done)
            vm.type("cat note")
            vm.expect("\nسلام\n")
            vm.type("beep")
            vm.expect("PC speaker off")
            vm.click(1182,113)
            vm.expect("Split enabled")
            vm.key("f12")
            vm.expect("Overlay 502")
            time.sleep(.65)
            vm.key("esc")
            vm.key("f11")
            time.sleep(.45)
            vm.type("store")
            vm.expect("Open Port Store")
            time.sleep(.75)
            vm.expect("LuaJIT window")
            vm.click(1345,272)
            vm.type("temperature", False)
            time.sleep(.6)
            for _ in range(2):
                vm.click(535,484)
                time.sleep(.6)
                vm.click(1140,640)
                time.sleep(.6)
            time.sleep(.6)
            vm.expect("Open Port\n")
            vm.screen()
            print("PASS BIOS, DHCP, launcher, split, overview, shell, Persian, local port", flush=True)
            print("PASS VirtIO touch" if TOUCH else "SKIP no multitouch",flush=True)
            install(vm)
            vm.key("ctrl","p")
            vm.expect("Screenshot saved")
        with wave.open(str(wav)) as f:
            assert len(set(f.readframes(f.getnframes())))>2
            print("PASS PC speaker delivered varying PCM samples",flush=True)
        with disk.open("rb") as f:
            f.seek(432)
            assert f.read(8)==b"OBNATIVE"
            f.seek(512)
            image=Path("build/native/kernel.bin").read_bytes()
            assert f.read(len(image))==image,"installed kernel differs from build"
        subprocess.run(["python3","tools/screenshot.py",str(disk),root+"/capture.png"],check=True)
        assert Image.open(root+"/capture.png").size==(1920,1080)
        with boot(disk,cd=False) as vm:
            vm.expect("OpenBerlyx volume")
            vm.expect("Screenshot restored")
            vm.key("f2")
            vm.type("cat test/note")
            vm.expect("\nسلام\n")
            vm.type("ports list")
            vm.expect("[+]  temp")
            vm.type("ports remove temp")
            vm.expect("temp removed")
            vm.type("net down")
            vm.expect("Disconnected")
            vm.type("net up")
            vm.wait(lambda: vm.log().count("DHCP 10.0.2.15")==2)
            vm.key("f5")
            time.sleep(.25)
            vm.click(490,562)
            vm.click(1090,469)
            vm.expect("Video 1280 x 720")
            vm.screen(1280,720)
            print("PASS identical kernel, disk boot, text, screenshot, ports, reconnect and display",flush=True)
        with boot(disk,cd=False) as vm:
            vm.screen(1280,720)
            vm.key("f2")
            vm.type("ports list")
            vm.expect("[ ]  temp")
        occupied=Path(root)/"occupied.raw"
        blank(occupied)
        with occupied.open("r+b") as f:
            f.seek(1024)
            f.write(b"keep me")
        with boot(occupied) as vm:
            setup(vm)
            vm.key("f9")
            time.sleep(.4)
            vm.click(560,599)
            vm.click(560,613)
            vm.expect("Install refused")
            assert "Install complete" not in vm.log()
        with occupied.open("rb") as f:
            assert f.read(1031)==b"\0"*1024+b"keep me"
        print("PASS second disk boot and non-empty disk refusal")


if __name__=="__main__":
    main()
