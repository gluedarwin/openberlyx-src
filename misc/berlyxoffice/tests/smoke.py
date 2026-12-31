"""Host checks for the actual x86-64 musl executable and its OB renderer."""

from pathlib import Path
import os
import re
import shutil
import sqlite3
import subprocess
import sys
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
EXE = Path(sys.argv[1]).resolve()


def test(home):
    env = dict(os.environ, HOME=str(home), XDG_CONFIG_HOME=str(home), LANG="C.UTF-8")

    env.pop("BO_PROBE_INPUT", None)

    def run(*args):
        p = subprocess.run(
            [EXE, *args], cwd=home, env=env, text=True, capture_output=True, timeout=60
        )
        if p.returncode:
            raise AssertionError((args, p.returncode, p.stdout, p.stderr))
        return p.stdout.strip()

    def convert(source, fmt, dest):
        run("convert", source, "--to", fmt, "-o", dest)
        output = home / dest
        if fmt == "pdf":
            assert output.read_bytes().startswith(b"%PDF-")
        else:
            with zipfile.ZipFile(output) as opened:
                assert opened.testzip() is None

    def probe(editor, *args):
        lines = run("--ob-probe", *args).splitlines()
        m = re.fullmatch(r"BerlyxOffice \| (\w+) \| (\d+) draw commands", lines[0])
        assert m and m[1] == editor and 10 < int(m[2]) <= 512, (args, lines[:8])
        assert len(lines) > 11, (args, lines[:8])
        assert not any("Open office files with ApexDesk?" in line for line in lines)
        print("PASS", lines[0], flush=True)
        return lines

    assert run("--version") == "berlyxoffice 1.1.0"
    assert run("eval", "SUM(2,3)") == "5"
    (home / "source.csv").write_text("7,5\n9,8\n")
    convert("source.csv", "xlsx", "sales.xlsx")
    run("set", "sales.xlsx", "B1", "=A1*3")
    run("recalc", "sales.xlsx")
    assert run("get", "sales.xlsx", "B1", "--raw") == "21"
    convert("sales.xlsx", "ods", "sales.ods")
    assert run("get", "sales.ods", "B1", "--raw") == "21"
    (home / "source.txt").write_text("BerlyxOffice test\nA second paragraph.\n")
    convert("source.txt", "docx", "memo.docx")
    convert("memo.docx", "odt", "memo.odt")
    assert "second paragraph" in run("cat", "memo.odt")
    convert("memo.docx", "pdf", "memo.pdf")
    shutil.copy(ROOT / "crates/apex-io/tests/data/pptx/test.pptx", home / "deck.pptx")
    convert("deck.pptx", "pdf", "slides.pdf")
    with sqlite3.connect(home / "sample.apexdb") as db:
        db.execute("CREATE TABLE samples (id INTEGER PRIMARY KEY, value TEXT)")
        db.execute("INSERT INTO samples(value) VALUES ('demo')")
    run("new-notebook", "notes.apexnote")
    assert (home / "notes.apexnote").stat().st_size
    print("PASS calculation, OOXML, ODF, PDF export and notebook creation", flush=True)
    home_draw = probe("Home")
    assert any(line.endswith(" BerlyxOffice") for line in home_draw)
    # Play actual button press/release events, then the text key.
    env["BO_PROBE_INPUT"] = "30,14 n"
    probe("Document")
    env["BO_PROBE_INPUT"] = "30,14 130,14 n"
    probe("Spreadsheet")
    env["BO_PROBE_INPUT"] = "42"
    sheet = probe("Spreadsheet", "--new-sheet")
    assert sum(line.endswith(" 42") for line in sheet) >= 2
    env["BO_PROBE_INPUT"] = "835,14"
    assert any(line.endswith(" F12") for line in probe("Home"))
    # The save dialog is a real in-window control. Locate its button in
    # the draw list since its vertical position depends on the directory.
    env["BO_PROBE_INPUT"] = "Sample 460,12"
    dialog = probe("Document", "--new-doc")
    assert any(line.endswith(" Sample") for line in dialog)
    saves = [line.split() for line in dialog if line.endswith(" Save")]
    x, y = [(int(x), int(y)) for x, y, _ in saves if int(y) > 100][-1]
    env["BO_PROBE_INPUT"] += f" {x+9},{y+9}"
    probe("Document", "--new-doc")
    del env["BO_PROBE_INPUT"]
    assert "Sample" in run("cat", "Document 1.docx")
    print("PASS typed text, native Save dialog, DOCX write and readback")
    for name, arg in [
        ("Document", "--new-doc"),
        ("Spreadsheet", "--new-sheet"),
        ("Presentation", "--new-slides"),
        ("Document", "memo.docx"),
        ("Spreadsheet", "sales.xlsx"),
        ("Presentation", "deck.pptx"),
        ("Database", "sample.apexdb"),
        ("Notebook", "notes.apexnote"),
        ("PDF", "memo.pdf"),
    ]:
        probe(name, arg)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        test(Path(tmp))
