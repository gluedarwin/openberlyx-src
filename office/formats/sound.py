"""Render user-entered notes to PCM. Optional local media conversion."""

import base64
import io
import math
import subprocess
import sys
import tempfile
import wave
from array import array
from pathlib import Path

RATE = 22050


def transcode(*args):
    subprocess.run(
        ["ffmpeg", "-v", "error", "-nostdin", "-y", *args], check=True, timeout=90
    )


def import_audio(path):
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp) / "audio.pcm"
        transcode(
            "-protocol_whitelist",
            "file",
            "-f",
            {"mp4": "mov", "wav": "wav", "mp3": "mp3"}[path.suffix[1:].lower()],
            "-i",
            path.resolve(),
            "-vn",
            "-ac",
            "1",
            "-ar",
            str(RATE),
            "-f",
            "s16le",
            "-fs",
            str(RATE * 122),
            out,
        )
        data = out.read_bytes()
        if len(data) > RATE * 120:
            raise ValueError("Maximum audio length is 60 seconds")
        return {"pcm": base64.b64encode(data).decode()}


def wav(values):
    raw = base64.b64decode(values.get("pcm", ""), validate=True)
    tempo = int(values.get("tempo", "120"))
    if not 40 <= tempo <= 240:
        raise ValueError("Tempo must be 40–240")
    step = round(RATE * 15 / tempo)
    samples = array("h", raw)
    if sys.byteorder == "big":
        samples.byteswap()
    samples.extend([0] * max(0, 16 * step - len(samples)))
    for i in range(16):
        for n in range(8):
            if values.get(f"n{i}.{n}") != "1":
                continue
            frequency = 261.6256 * 2 ** ([0, 2, 4, 5, 7, 9, 11, 12][n] / 12)
            for j in range(step):
                env = min(1, j / 100, (step - j) / 200)
                amp = int(3100 * env * math.sin(math.tau * frequency * j / RATE))
                pos = i * step + j
                samples[pos] = min(32767, max(-32768, samples[pos] + amp))
    if sys.byteorder == "big":
        samples.byteswap()
    buf = io.BytesIO()
    with wave.open(buf, "wb") as stream:
        stream.setparams((1, 2, RATE, 0, "NONE", ""))
        stream.writeframes(samples.tobytes())
    return buf.getvalue()


def audio(values, kind):
    data = wav(values)
    if kind == "wav":
        return data
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        src = root / "notes.wav"
        src.write_bytes(data)
        out = root / ("out." + kind)
        if kind == "mp3":
            transcode("-i", src, out)
        else:
            if values.get("video"):
                clip = root / "back.mp4"
                clip.write_bytes(base64.b64decode(values["video"]))
                args = [
                    "-stream_loop",
                    "-1",
                    "-protocol_whitelist",
                    "file",
                    "-f",
                    "mov",
                    "-i",
                    clip,
                ]
            elif values.get("still"):
                from ..render import background

                image = root / "cover.png"
                background({"bitmap": values["still"]}).save(image)
                args = ["-loop", "1", "-i", image]
            else:
                args = ["-f", "lavfi", "-i", "color=c=0x222630:s=640x400"]
            transcode(
                *args,
                "-i",
                src,
                "-map",
                "0:v:0",
                "-map",
                "1:a:0",
                "-shortest",
                "-vf",
                "scale=640:400",
                "-pix_fmt",
                "yuv420p",
                "-threads",
                "2",
                out,
            )
        return out.read_bytes()


def movie(slides):
    from .exchange import slide_image

    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        for i, s in enumerate(slides):
            (root / f"{i}.png").write_bytes(slide_image(s, "png"))
        out = root / "slides.mp4"
        transcode(
            "-framerate",
            "1/3",
            "-i",
            root / "%d.png",
            "-r",
            "24",
            "-pix_fmt",
            "yuv420p",
            "-threads",
            "2",
            out,
        )
        return out.read_bytes()
