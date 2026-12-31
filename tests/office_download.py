"""Exercise the system installer using a temporary TLS mirror of the published files."""
from pathlib import Path
import socket
import ssl
import subprocess
import tempfile
import threading
import time
import sys
from PIL import ImageChops
from boot import boot, setup

host = "raw.githubusercontent.com"
release_path = "/gluedarwin/openberlyx-src/OBports-pkgs/dist/berlyxoffice/"
manifest = Path("vendor/additional/office.tsv").read_text().splitlines()[1:]
directory = Path(sys.argv[1])
assert (directory / "office.tsv").read_bytes() == Path("vendor/additional/office.tsv").read_bytes()


def serve(sock, ctx):
    for line in manifest:
        leaf, size, _ = line.split()
        conn, _ = sock.accept()
        with conn:
            conn.settimeout(90)
            head = b""
            while b"\r\n\r\n" not in head:
                buf = conn.recv(4096)
                assert buf
                head += buf
            assert head.startswith(("CONNECT "+host+":443 ").encode())
            conn.sendall(b"HTTP/1.1 200 OK\r\n\r\n")
            with ctx.wrap_socket(conn, server_side=True) as tls:
                assert tls.recv(4096).split()[1].decode() == release_path + leaf
                print("GET", leaf, flush=True)
                tls.sendall(f"HTTP/1.1 200 OK\r\nContent-Length: {size}\r\n\r\n".encode())
                tls.sendall((directory / leaf).read_bytes())


def check(vm):
    setup(vm)
    vm.key("f2")
    vm.expect("Open Terminal")
    time.sleep(.7)

    def run(line, marker):
        start = len(vm.log())
        vm.type(line)
        vm.wait(lambda: "ELF exit " in vm.log()[start:], 360)
        output = vm.log()[start:]
        assert marker in output and "ELF exit 0," in output, output
        print("PASS", line, flush=True)
        time.sleep(.5)

    run("fix install berlyxoffice", "Installed BerlyxOffice-")
    run("fixpkg info berlyxoffice", "misc/berlyxoffice  BerlyxOffice")
    run("fixpkg run misc/berlyxoffice --version", "berlyxoffice 1.1.0")
    run("berlyxoffice eval 41+1", "\n42\n")
    vm.type("berlyxoffice")
    vm.expect("Open BerlyxOffice")
    vm.expect("BerlyxOffice ready (", 150)
    time.sleep(1)
    vm.screen().save("build/office-home.png")
    print("PASS native GUI startup", flush=True)
    vm.click(510, 569)
    time.sleep(3)
    blank = vm.screen()
    blank.save("build/office-doc.png")
    vm.type("Sample", enter=False)
    time.sleep(3)
    typed = vm.screen()
    typed.save("build/office-typed.png")
    # Ignore the caret, status bar and changing clock. Check inside the page.
    region = (660, 545, 760, 600)
    diff = ImageChops.difference(blank.crop(region), typed.crop(region)).convert("RGB")
    bbox = diff.getbbox()
    assert bbox and bbox[2] - bbox[0] > 35, "No text appeared on the page"
    print("PASS document text entry", flush=True)
    assert "ELF fault" not in vm.log() and "Script did not yield" not in vm.log()


with tempfile.TemporaryDirectory(dir="build") as root, socket.socket() as sock:
    p = Path(root).resolve()

    def sslcmd(*args):
        subprocess.run(["openssl", *args], cwd=p, check=True, stderr=subprocess.PIPE)

    sslcmd("req", "-newkey", "rsa:2048", "-nodes", "-keyout", "root.key", "-x509",
           "-days", "2", "-subj", "/CN=OB Test CA", "-out", "root.pem")
    sslcmd("x509", "-in", "root.pem", "-outform", "DER", "-out", "ca")
    sslcmd("req", "-newkey", "rsa:2048", "-nodes", "-keyout", "site.key", "-new",
           "-subj", "/CN="+host, "-out", "site.csr")
    (p / "ext").write_text("subjectAltName=DNS:"+host+"\n")
    sslcmd("x509", "-req", "-in", "site.csr", "-CA", "root.pem", "-CAkey", "root.key",
           "-CAcreateserial", "-days", "1", "-extfile", "ext", "-out", "site.pem")
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(p / "site.pem", p / "site.key")
    sock.bind(("127.0.0.1", 0))
    sock.listen()
    threading.Thread(target=serve, args=(sock, ctx), daemon=True).start()
    (p / "proxy").write_text("10.0.2.2:%d" % sock.getsockname()[1])
    devices = ["-fw_cfg", f"name=opt/ob/ca,file={p}/ca",
               "-fw_cfg", f"name=opt/ob/proxy,file={p}/proxy"]
    with boot(None, local=True, devices=devices+["-m", "2048"]) as vm:
        try:
            check(vm)
        finally:
            print(vm.log()[-750:])
