"""Obtain a lease and transfer a real HTTP response over QEMU's USB RNDIS NIC."""

import http.server
import threading
import time

from boot import boot, setup


class Site(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        body = b"usb-frame-" * 500 + b"OB-tether-received\n"
        self.send_response(200)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)


with http.server.HTTPServer(("127.0.0.1", 0), Site) as server:
    threading.Thread(target=server.serve_forever, daemon=True).start()
    with boot(
        None,
        devices=[
            "-device",
            "pci-ohci,id=ohci",
            "-netdev",
            "user,id=phone,net=10.55.0.0/24,host=10.55.0.2,dns=10.55.0.3",
            "-device",
            "usb-net,bus=ohci.0,netdev=phone",
        ],
    ) as vm:
        setup(vm)
        vm.expect("USB RNDIS ready")
        vm.expect("DHCP 10.55.0.15", 12)
        vm.key("f2")
        vm.expect("Open Terminal")
        time.sleep(0.8)
        vm.type("wget -O /tmp/usb http", False)
        vm.key("shift", "semicolon")
        vm.type("//10.55.0.2", False)
        vm.key("shift", "semicolon")
        vm.type(str(server.server_port) + "/")
        vm.expect("ELF exit 0", 35)
        vm.type("tail -c 19 /tmp/usb")
        vm.expect("OB-tether-received", 10)
        print("PASS OB USB RNDIS DHCP and HTTP")
