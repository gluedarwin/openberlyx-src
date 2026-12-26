"""Integration with actual x86-64 ELF files and a local echo fixture."""
from boot import boot, setup
from pathlib import Path
import os, shlex, socket, subprocess, tempfile, threading, time

def server(s):
    if s.type == socket.SOCK_STREAM:
        conn, _ = s.accept()
        with conn:
            conn.sendall(conn.recv(64))
    else:
        data, address = s.recvfrom(1024)
        s.sendto(data,address)

def check(root):
    bundle=root/'bundle'
    client=root/'client'
    src=root/'check.lua'
    src.write_text("""local f=require('jit.util')
jit.opt.start('hotloop=10')
local n=0
for i=1,10000 do n=n+i end
assert(n==50005000 and f.traceinfo(1))
print('compiled trace OK')
local text=ui.entry{changed=function(_,v) print('entry '..v) end}
local go=ui.button{text='Run',clicked=function() print('button OK') end}
ui.run(ui.row{pad=48,text,go})
""")
    subprocess.run([*shlex.split(os.environ.get("MUSL_CC","musl-gcc")), "-static", "-no-pie","-s","tests/client.c","-o",client],check=True)
    subprocess.run(["python3","tools/elfpack.py",bundle,"/commands=abi/commands.txt","/bin/check="+str(client),"/check.lua="+str(src),
                    "/bin/echo=/usr/bin/echo","/lib64/ld-linux-x86-64.so.2=/lib64/ld-linux-x86-64.so.2",
                    "/lib/x86_64-linux-gnu/libc.so.6=/lib/x86_64-linux-gnu/libc.so.6"],check=True)
    with socket.socket() as tcp, socket.socket(type=socket.SOCK_DGRAM) as udp:
        for s in tcp,udp:
            s.bind(('127.0.0.1',0))
            if s is tcp: s.listen(1)
            threading.Thread(target=server,args=(s,),daemon=True).start()
        with boot(None,bundle=bundle,local=True) as vm:
            vm.expect("DHCP ")
            setup(vm)
            vm.key("f2")
            vm.expect("Open Terminal")
            time.sleep(.5)
            vm.type("berlyx-utils check %d %d"%(tcp.getsockname()[1],udp.getsockname()[1]))
            vm.expect("234 executable names OK")
            vm.expect("signal OK")
            vm.expect("UDP OK")
            vm.expect("ELF exit 0")
            print("PASS static ELF, fork, exec, wait, mmap, OB files, poll, TCP, UDP",flush=True)
            vm.type("berlyx-utils echo dynamic")
            vm.expect("\ndynamic\n")
            vm.type("busybox sh -c 'echo pipeline > saved'")
            vm.wait(lambda:vm.log().count("ELF exit 0")>=3)
            vm.type("busybox sh -c 'cat saved | wc -c'")
            vm.expect("\n9\n")
            vm.wait(lambda:vm.log().count("ELF exit 0")>=4)
            print("PASS glibc PIE, musl shell redirection and pipeline",flush=True)
            vm.type("berlyx-utils check fault")
            vm.expect("ELF fault 14")
            vm.expect("ELF exit 139")
            vm.type("berlyx-utils check spin")
            time.sleep(.6)
            vm.key("esc")
            vm.expect("ELF exit 130")
            print("PASS supervisor-page fault and timer preemption",flush=True)
            vm.type("gui /check.lua")
            vm.expect("compiled trace OK")
            vm.expect("LuaJIT window")
            time.sleep(.6)
            vm.click(610,450)
            vm.type("test",False)
            vm.expect("entry test")
            vm.key("alt","shift")
            vm.type("sghl",False)
            vm.expect("entry testسلام")
            vm.key("shift","alt")
            vm.key("tab")
            vm.key("ret")
            vm.expect("button OK")
            vm.key('f4')
            vm.wait(lambda:vm.log().count("LuaJIT window")>=2)
            print("PASS JIT trace, UTF-8 entry, focus, button and two LuaJIT windows",flush=True)
            print(vm.log(),flush=True)

if __name__=="__main__":
    with tempfile.TemporaryDirectory(dir="build") as root:
        check(Path(root).resolve())
