"""Loopback-only HTTPS origin for testing the reader, without a remote website."""
from pathlib import Path
import tempfile, ssl, threading, socket, subprocess, time
from boot import boot, setup

def serve(sock, ctx, paths):
    for i in range(4):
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
                    body = [
                        b'',
                        b'''<!DOCTYPE html><html xmlns="http://www.w3.org/1999/xhtml"><head><link rel="stylesheet" href="/office.css"/></head>
                        <body><main><h1 id="title">Untouched</h1><p><span id="mount"></span></p>
                        <button onclick="document.getElementById('title').textContent='Changed'">Change title</button>
                        <p><a href="/page">View example</a></p>
                        <img src="/test.png" alt="test image"/></main>
                        <script type="text/typescript">const s: string = 'Berlyx'; document.querySelector('#title').textContent='Open'+s+' Web';</script>
                        <script type="text/tsx">const Banner = () => <strong style={{color:"#146c32"}}>Rendered with TSX</strong>;
                        preact.render(<Banner/>,document.getElementById("mount"));</script></body></html>''',
                        b'body {background: #e7f2ff; color: #152139} main {max-width: 540px; margin: 20px auto; padding: 24px; background: white; text-align:center} h1 {color:#305beb} button{background:#305beb;color:white; width:220px; margin:auto}',
                        pic][i]
                    tls.sendall(b'HTTP/1.1 200 OK\r\nContent-Length: %d\r\n\r\n'%len(body)+body)

import io
from PIL import Image
buf=io.BytesIO()
Image.new('RGB',(132,28),'#47ccd4').save(buf,'PNG')
pic=buf.getvalue()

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
        vm.expect("Web layout",30)
        time.sleep(.9)
        assert paths == [b'/',b'/ReadMe',b'/office.css',b'/test.png']
        assert '1 images, 1 links' in vm.log()
        pic=vm.screen().crop((416,162,1504,858))
        colors=pic.getcolors(1088*696)
        assert any(color==(71,204,212) and amount>=3000 for amount,color in colors)
        assert any(color==(20,108,50) for _,color in colors)
        title=pic.crop((276,185,811,236))
        blue=[x for x in range(title.width) if any(title.getpixel((x,y))==(48,91,235) for y in range(title.height))]
        assert len(blue)>100 and abs(max(blue)+min(blue)-title.width)<8
        vm.click(960,462)
        vm.wait(lambda: vm.log().count('Web layout')>1,10)
        time.sleep(.5)
        assert vm.screen().crop((692,347,1227,398)).tobytes()!=title.tobytes()
        print("PASS XHTML, external CSS, image, TypeScript, TSX, centering and click handler")
