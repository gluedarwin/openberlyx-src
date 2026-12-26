import tkinter as tk
from .shell import PANEL, INK, ACCENT


def textview(shell, doc, frame, change, pages=None):
    editor = tk.Text(
        frame,
        wrap="word",
        padx=32,
        pady=26,
        spacing3=5,
        bg="#fbfaf7",
        fg="#1c2735",
        font=("TkDefaultFont", 14),
        relief="flat",
        width=32,
    )
    editor.pack(side="left", fill="both", expand=True)
    preview = None
    if pages is not None:
        preview = tk.Text(
            frame,
            wrap="word",
            width=36,
            padx=18,
            pady=18,
            bg=PANEL,
            fg=INK,
            relief="flat",
        )
        preview.pack(side="right", fill="both", padx=(14, 0))
        preview.tag_configure(
            "title", font=("TkDefaultFont", 17, "bold"), foreground=ACCENT
        )

    def show():
        if preview is None:
            return
        preview.config(state="normal")
        preview.delete("1.0", "end")
        for heading, page in pages(doc.values):
            preview.insert("end", heading + "\n\n", "title")
            preview.insert("end", page + "\n\n")
        preview.config(state="disabled")

    editor.insert("1.0", doc.values.get("text", ""))
    editor.edit_modified(False)

    def modified(event):
        if editor.edit_modified():
            change(text=editor.get("1.0", "end-1c"))
            editor.edit_modified(False)
            show()

    editor.bind("<<Modified>>", modified)
    shell.preview = show
    show()
