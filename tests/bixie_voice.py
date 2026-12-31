"""Run an opt-in AC97 microphone test against OB with no live audio devices.

OB_VOICE must point to the pinned English package. FFmpeg's flite source
creates the prerecorded input only. The OB guest processes and answers it.
"""
import os
from pathlib import Path
import subprocess
import tempfile
import time

from boot import boot, setup


def clip(words):
    return subprocess.check_output([
        "ffmpeg", "-v", "error", "-f", "lavfi", "-i", f"flite=text={words}:voice=kal",
        "-ac", "2", "-ar", "48000", "-f", "s16le", "-",
    ])


pack = Path(os.environ["OB_VOICE"]).resolve(strict=True)
with tempfile.TemporaryDirectory(dir="build") as tmp:
    path = Path(tmp).resolve()
    silence = bytes(192000)
    training = [clip(phrase) for phrase in (
        "beak see", "hey beak see", "wake up beak see daddy is home"
    )]
    clips = training + [training[1], clip("what time is it")]
    (path / "input.pcm").write_bytes(silence * 2 + silence.join(clips) + silence * 4)
    config = path / "alsa.conf"
    config.write_text(f'''pcm.null {{ type null }}
pcm.obtest {{
    type file
    slave.pcm "null"
    file "/dev/null"
    infile "{path}/input.pcm"
    format "raw"
}}
''')
    os.environ["ALSA_CONFIG_PATH"] = str(config)
    devices = [
        "-m", "2048", "-audiodev",
        "alsa,id=audio,in.dev=obtest,out.dev=null,in.frequency=48000,out.frequency=48000",
        "-device", "AC97,audiodev=audio",
        "-device", f"loader,file={pack},addr=0x59000000,force-raw=on",
    ]
    with boot(None, devices=devices) as vm:
        setup(vm)
        vm.expect("English voice ready", 150)
        time.sleep(.8)
        vm.key("meta_l", "b")
        vm.expect("Open Bixie")
        time.sleep(.8)
        vm.click(1141, 946)
        vm.expect("microphone enabled", 10)
        vm.key("esc")
        vm.expect("wake match", 50)
        assert vm.log().count("wake sample learned") == 3
        vm.expect("transcription complete", 150)
        time.sleep(.9)
        vm.screen().save("build/wake.png")
        vm.expect("Bixie desktop response", 5)
        vm.expect("spoken reply complete", 60)
        assert vm.log().count("Open Bixie") >= 2
        print("PASS microphone, training, wake, transcription, status query and spoken reply")
