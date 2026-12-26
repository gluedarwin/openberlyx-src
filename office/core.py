"""UI-independent project model. One mutation produces one undo step."""

from pathlib import Path
from tempfile import NamedTemporaryFile
import os

APPS = dict(
    Kesh="kesh",
    Khoon="khnsing",
    Chin="chin",
    Nevis="nvis",
    Neshoon="neshoon",
    Vizi="vizi",
)


def atomic(path, payload):
    path = Path(path)
    with NamedTemporaryFile(dir=path.parent, delete=False) as tmp:
        name = Path(tmp.name)
        try:
            tmp.write(payload)
            tmp.flush()
            os.fsync(tmp.fileno())
        except BaseException:
            tmp.close()
            name.unlink(missing_ok=True)
            raise
    try:
        os.replace(name, path)
    finally:
        name.unlink(missing_ok=True)


class Document:
    def __init__(self, app, values=None, path=None):
        self.app = app
        self.ext = APPS[app]
        self.path = path
        self.values = dict(values or {})
        self.saved = self.values.copy()
        self.past, self.future = [], []

    @property
    def dirty(self):
        return self.values != self.saved

    def change(self, **fields):
        updated = {**self.values, **fields}
        if updated != self.values:
            self.past = self.past[-99:] + [self.values]
            self.future.clear()
            self.values = updated

    def step(self, redo=False):
        src, dest = (self.future, self.past) if redo else (self.past, self.future)
        if src:
            dest.append(self.values)
            self.values = src.pop()

    def save(self, path):
        from .formats.project import encode

        path = Path(path)
        if path.suffix.lower() != "." + self.ext:
            raise ValueError("Expected ." + self.ext)
        atomic(path, encode(self.ext, self.values))
        self.saved, self.path = self.values.copy(), path

    @classmethod
    def open(cls, app, path):
        from .formats.project import decode

        path = Path(path)
        if path.suffix.lower() != "." + APPS[app]:
            raise ValueError("Wrong project extension")
        fields = decode(APPS[app], path.read_bytes())
        # Reject invalid geometry and tempo before replacing the active editor.
        if app == "Kesh":
            from .render import strokes, background

            try:
                list(strokes(fields))
                if fields.get("bitmap"):
                    background(fields)
            except (TypeError, KeyError, ImportError) as exc:
                raise ValueError("Cannot read drawing") from exc
        if app == "Khoon" and not 40 <= int(fields.get("tempo", "120")) <= 240:
            raise ValueError("Invalid tempo")
        return cls(app, fields, path)
