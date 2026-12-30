"""Generate a small local AV calibration clip and exercise both native outputs."""
import http.server
import subprocess
import tempfile
import threading
import time
from pathlib import Path
from boot import boot,setup

with tempfile.TemporaryDirectory(dir="build") as root:
    clip=Path(root)/"clip.mp4"
    subprocess.run(["ffmpeg","-v","error","-f","lavfi","-i","testsrc2=size=160x90:rate=6",
        "-f","lavfi","-i","sine=frequency=550:sample_rate=48000","-t","2","-c:v","libx264",
        "-preset","ultrafast","-threads","1","-c:a","aac","-ac","2",str(clip)],check=True)
    class Site(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            body=clip.read_bytes()
            self.send_response(200)
            self.send_header("Content-Length",str(len(body)))
            self.end_headers()
            self.wfile.write(body)
    with http.server.HTTPServer(("127.0.0.1",0),Site) as server:
        threading.Thread(target=server.serve_forever,daemon=True).start()
        with boot(None,local=True,devices=['-audiodev','none,id=snd','-device','AC97,audiodev=snd']) as vm:
            def run(cmd,timeout=35):
                count=vm.log().count("ELF exit 0")
                vm.type(cmd)
                vm.wait(lambda:vm.log().count("ELF exit 0")>count,timeout)
                time.sleep(.55)
            try:
                setup(vm)
                vm.key("f2")
                vm.expect("Open Terminal")
                time.sleep(.8)
                run("fix mpv")
                run("mpv --version")
                vm.type("wget -O /tmp/a.mp4 http",False)
                vm.key("shift","semicolon")
                vm.type("//10.0.2.2",False)
                vm.key("shift","semicolon")
                run(str(server.server_port)+"/clip.mp4")
                run("mpv --no-terminal --ao=ob --vo=ob /tmp/a.mp4",90)
                assert "PCM device streaming" in vm.log() and "OB video " in vm.log()
                assert "fault" not in vm.log().lower()
                print("PASS FFmpeg, OB video frames and AC97 submissions")
            finally:
                print(vm.log()[-1220:])
