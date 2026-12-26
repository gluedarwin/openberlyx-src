from pathlib import Path
import tempfile
from unittest.mock import patch
from office.core import Document, APPS
from office.formats.project import decode

with tempfile.TemporaryDirectory() as folder:
    for name, ext in APPS.items():
        path = Path(folder) / ("test." + ext)
        d = Document(name)
        d.change(description="درود\n💎\0", other="", text=" leading\nspace ")
        d.save(path)
        data = path.read_bytes()
        d.change(description="changed")
        assert d.dirty
        d.step()
        assert not d.dirty
        d.step(True)
        assert d.dirty
        with patch("office.core.os.replace", side_effect=OSError):
            try:
                d.save(path)
            except OSError:
                pass
            else:
                raise AssertionError
        assert path.read_bytes() == data and d.dirty
        opened = Document.open(name, path)
        assert opened.values == d.saved
        opened.save(path)
        assert path.read_bytes() == data
        for bad in [data[:-1], b"BO2\n", data + b"61 62\n61 63\n", data + b"ff 42\n"]:
            try:
                decode(ext, bad)
            except ValueError:
                pass
            else:
                raise AssertionError
    assert len(list(Path(folder).iterdir())) == 6
print("PASS six project formats, Unicode, undo/redo, corrupted records, failed replace")
