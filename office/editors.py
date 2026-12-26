"""Desktop adapters. Project fields contain data only."""

from importlib import import_module
import tkinter as tk
from tkinter import filedialog as files, messagebox as msg
from .shell import BG, PANEL, INK, ACCENT, button
from .core import atomic
from .formats import exchange


def mount(shell, doc):
    app = doc.app
    bar = tk.Frame(shell.body, bg=BG)
    bar.pack(fill="x", pady=(0, 12))

    def change(**fields):
        doc.change(**fields)
        shell.update_title()

    def protect(action):
        try:
            action()
        except Exception as error:
            msg.showerror("Operation failed", str(error))

    def load():
        path = files.askopenfilename(
            filetypes=[
                (
                    "Supported files",
                    " ".join("*." + ext for ext in exchange.INPUT[app].split()),
                )
            ]
        )
        if not path:
            return
        values = exchange.read(path, app)
        if not shell.confirm():
            return
        from .core import Document

        new = Document(app)
        new.change(**values)
        shell.doc = new
        shell.refresh()

    def export(kind):
        path = files.asksaveasfilename(
            defaultextension="." + kind, filetypes=[(kind.upper(), "*." + kind)]
        )
        if path:
            if not path.lower().endswith("." + kind):
                raise ValueError("Expected ." + kind)
            atomic(path, exchange.export(doc, kind))
            shell.status.config(text="Exported " + path)

    button(bar, "Import", lambda: protect(load))
    menu = tk.Menubutton(bar, text="Export ▾", bg=PANEL, fg=INK, padx=12, pady=8)
    menu.pack(side="left")
    menu.menu = tk.Menu(menu, tearoff=False)
    menu.configure(menu=menu.menu)
    for kind in exchange.OUTPUT[app].split():
        menu.menu.add_command(
            label=kind.upper(), command=lambda k=kind: protect(lambda: export(k))
        )

    frame = tk.Frame(shell.body, bg=BG)
    frame.pack(fill="both", expand=True)

    def hint(text):
        tk.Label(bar, text=text, bg=BG, fg=ACCENT).pack(side="left", padx=10)

    # Only load the editor selected by this executable.
    module = import_module(f".{app}.editor", package=__package__)
    module.mount(shell, doc, bar, frame, change, protect, hint)
