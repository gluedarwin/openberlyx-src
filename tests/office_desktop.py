from office.shell import Shell, APPS
from office.core import Document
from office.formats.exchange import read, export, OUTPUT
from tempfile import TemporaryDirectory
from pathlib import Path
import json, subprocess, zipfile, tkinter as tk
from xml.etree import ElementTree as ET


def widgets(w, cls):
    for child in w.winfo_children():
        if isinstance(child, cls):
            yield child
        yield from widgets(child, cls)


w = Shell("Kesh")
with TemporaryDirectory() as folder:
    folder = Path(folder)
    for app, ext in APPS.items():
        w.tabs[app].invoke()
        w.update()
        assert w.doc.app == app
        if app == "Kesh":
            c = next(widgets(w.body, tk.Canvas))
            c.event_generate("<Button-1>", x=20, y=20)
            c.event_generate("<ButtonRelease-1>", x=200, y=200)
        elif app == "Chin":
            next(widgets(w.body, tk.Entry)).insert(0, "42")
        elif app == "Khoon":
            list(widgets(w.body, tk.Button))[-1].invoke()
        else:
            next(widgets(w.body, tk.Text)).insert("1.0", "A & B\n---\nC")
        w.update()
        d = w.doc
        assert d.dirty, app
        project = folder / ("new." + ext)
        d.save(project)
        assert Document.open(app, project).values == d.values
        for kind in OUTPUT[app].split():
            path = folder / (app + "." + kind)
            path.write_bytes(export(d, kind))
            if kind.endswith("zip"):
                with zipfile.ZipFile(path) as z:
                    assert len(z.namelist()) == 2 and z.testzip() is None
            elif kind in ("mp4", "mp3", "wav"):
                streams = json.loads(
                    subprocess.check_output(
                        ["ffprobe", "-v", "error", "-show_streams", "-of", "json", path]
                    )
                )["streams"]
                assert ("audio" if app == "Khoon" else "video") in [
                    s["codec_type"] for s in streams
                ]
                if app == "Khoon":
                    assert read(path, app)["pcm"]
            elif app == "Vizi":
                if kind == "xhtml":
                    ET.parse(path)
                assert ("A & B" if kind == "md" else "A &amp; B") in read(path, app)[
                    "text"
                ]
            elif app == "Kesh":
                from office.render import raster

                assert raster(read(path, app)).getpixel((50, 50))[0] < 120
            elif app == "Chin":
                assert read(path, app)["A1"] == "42"
            else:
                assert "A & B" in read(path, app)["text"]
        print("PASS", app, OUTPUT[app], flush=True)
w.destroy()
