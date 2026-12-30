"""Loopback-only HTTPS origin for testing the reader, without a remote website."""
from pathlib import Path
import tempfile, ssl, threading, socket, subprocess, time
from boot import boot, setup

# Guest tests use a local HTTPS origin and a temporary CA. No credentials.
import os
model=os.getenv("BIXIE_CHECKPOINT")
host="huggingface.co" if model else "raw.githubusercontent.com"
source=Path(model or "vendor/additional/luma.obfix")
def serve(sock,ctx,paths):
    conn,_=sock.accept()
    with conn:
        conn.settimeout(90)
        head=b""
        while b"\r\n\r\n" not in head:
            block=conn.recv(4096)
            if not block:return
            head+=block
        assert head.startswith(("CONNECT "+host+":443 ").encode())
        conn.sendall(b"HTTP/1.1 200 OK\r\n\r\n")
        with ctx.wrap_socket(conn,server_side=True) as tls:
            url=tls.recv(4096).split()[1].decode()
            assert url.endswith(source.name)
            paths.append(url)
            print("Requested",url,flush=True)
            tls.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: %d\r\n\r\n"%source.stat().st_size)
            with source.open("rb") as f:
                tls.sendall(f.read(4096))
                time.sleep(5)
                while data:=f.read(65536):
                    tls.sendall(data)
                    if f.tell()%(16<<20)==0: print(f.tell(),flush=True)

with tempfile.TemporaryDirectory(dir="build") as root,socket.socket() as sock:
    p=Path(root).resolve()
    def sslcmd(*args):
        subprocess.run(["openssl",*args],cwd=p,check=True,stderr=subprocess.PIPE)
    sslcmd("req","-newkey","rsa:2048","-nodes","-keyout","root.key","-x509","-days","2","-subj","/CN=OB Test CA","-out","root.pem")
    sslcmd("x509","-in","root.pem","-outform","DER","-out","ca")
    sslcmd("req","-newkey","rsa:2048","-nodes","-keyout","site.key","-new","-subj","/CN="+host,"-out","site.csr")
    (p/"ext").write_text("subjectAltName=DNS:"+host+"\n")
    sslcmd("x509","-req","-in","site.csr","-CA","root.pem","-CAkey","root.key","-CAcreateserial","-days","1","-extfile","ext","-out","site.pem")
    ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(p/'site.pem',p/'site.key')
    sock.bind(('127.0.0.1',0))
    sock.listen()
    paths=[]
    threading.Thread(target=serve,args=(sock,ctx,paths),daemon=True).start()
    (p/'proxy').write_text('10.0.2.2:%d'%sock.getsockname()[1])
    devices=['-fw_cfg',f'name=opt/ob/ca,file={p}/ca','-fw_cfg',f'name=opt/ob/proxy,file={p}/proxy']
    with boot(None,local=True,devices=devices+["-m","2048"]) as vm:
        try:
            setup(vm)
            if model:
                vm.key("meta_l","b")
                vm.expect("Open Bixie")
                time.sleep(.9)
                vm.click(1066,534)
                time.sleep(.8)
                vm.click(1147,660)
            else:
                vm.key("f2")
                vm.expect("Open Terminal")
                time.sleep(.8)
                vm.type("fixpkg install --online luma")
            vm.wait(lambda:bool(paths),35)
            vm.key("esc" if model else "meta_l")
            time.sleep(.8)
            if model:vm.key("esc")
            else:vm.key("meta_l")
            time.sleep(.8)
            vm.key("f3")
            vm.expect("Open Theropoda",4)
            assert "HTTPS 200" not in vm.log()
            print("PASS opening editor during HTTPS download",flush=True)
            vm.expect("Verified and ready" if model else "Installed 1.0.0",1800 if model else 50)
            print("PASS verified "+source.name)
        finally:
            print(vm.log()[-620:])
