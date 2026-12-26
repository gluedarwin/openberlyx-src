"""Loopback-only HTTPS origin for testing the reader, without a remote website."""
from pathlib import Path
import tempfile, ssl, threading, socket, subprocess, time
from boot import boot, setup

def serve(sock, ctx, paths):
    for i in range(2):
        conn,_=sock.accept()
        with conn:
            conn.settimeout(12)
            head=b''
            while b'\r\n\r\n' not in head:
                packet=conn.recv(1024)
                if not packet:return
                head+=packet
            assert head.startswith(b'CONNECT reader.test:443 ')
            conn.sendall(b'HTTP/1.1 200 OK\r\n\r\n')
            with ctx.wrap_socket(conn,server_side=True) as tls:
                request=tls.recv(4096)
                paths.append(request.split()[1])
                if i==0:
                    tls.sendall(b'HTTP/1.1 302 Found\r\nLocation: /ReadMe\r\nContent-Length: 0\r\n\r\n')
                else:
                    body=b'<h1>One &amp; two</h1><a href="/news">news</a>'+b''.join(b'<p>%d R&amp;D &euro; &#x633;</p>'%j for j in range(70))
                    tls.sendall(b'HTTP/1.1 200 OK\r\nContent-Length: %d\r\n\r\n'%len(body)+body)

with tempfile.TemporaryDirectory(dir="build") as root,socket.socket() as sock:
    p=Path(root).resolve()
    def sslcmd(*args):
        subprocess.run(["openssl",*args],cwd=p,check=True,stderr=subprocess.PIPE)
    sslcmd("req","-newkey","rsa:2048","-nodes","-keyout","root.key","-x509","-days","2","-subj","/CN=OB Test CA","-out","root.pem")
    sslcmd("x509","-in","root.pem","-outform","DER","-out","ca")
    sslcmd("req","-newkey","rsa:2048","-nodes","-keyout","site.key","-new","-subj","/CN=reader.test","-out","site.csr")
    (p/"ext").write_text("subjectAltName=DNS:reader.test\n")
    sslcmd("x509","-req","-in","site.csr","-CA","root.pem","-CAkey","root.key","-CAcreateserial","-days","1","-extfile","ext","-out","site.pem")
    ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(p/'site.pem',p/'site.key')
    sock.bind(('127.0.0.1',0))
    sock.listen()
    paths=[]
    threading.Thread(target=serve,args=(sock,ctx,paths),daemon=True).start()
    (p/'proxy').write_text('10.0.2.2:%d'%sock.getsockname()[1])
    devices=['-fw_cfg',f'name=opt/ob/ca,file={p}/ca','-fw_cfg',f'name=opt/ob/proxy,file={p}/proxy']
    with boot(None,local=True,devices=devices) as vm:
        setup(vm)
        vm.key('f2')
        vm.expect('Open Terminal')
        time.sleep(.8)
        vm.type('web reader.test')
        vm.expect('Reader 72 lines, 1 links',18)
        assert paths==[b'/',b'/ReadMe']
        time.sleep(1)
        first=vm.screen().crop((455,306,1240,450))
        vm.key('pgdn')
        time.sleep(.7)
        assert vm.screen().crop((455,306,1240,450)).tobytes()!=first.tobytes()
        print('PASS TLS, redirect, HTML reader and paging')
        from boot import TOUCH
        if TOUCH:
            def contact(kind,axis='x',v=0):
                return {'type':'mtt','data':{'type':kind,'slot':0,'tracking-id':-1 if kind=='end' else 45,'axis':axis,'value':v}}
            vm.key('pgup')
            time.sleep(.6)
            vm.command('input-send-event',events=[contact('begin'),contact('data','x',16000),contact('data','y',20000)])
            time.sleep(.15)
            for i in range(10):
                vm.command('input-send-event',events=[contact('data','y',20000-(i+1)*620)])
                time.sleep(.025)
            vm.command('input-send-event',events=[contact('end')])
            coast=vm.screen().crop((500,310,1180,640))
            time.sleep(.7)
            end=vm.screen().crop((500,310,1180,640))
            assert coast.tobytes()!=end.tobytes(),'no inertia after touch release'
            print('PASS touch swipe and momentum')
