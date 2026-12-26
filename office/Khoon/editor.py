import tkinter as tk
from pathlib import Path
import base64
from tkinter import filedialog as files
from ..formats import exchange
from ..shell import BG, PANEL, INK, ACCENT, button


def mount(shell, doc, bar, frame, change, protect, hint):

    def cover():
        path = files.askopenfilename(
            filetypes=[("Background", "*.jpg *.png *.jpeg *.mp4")]
        )
        if path:
            f = Path(path)
            if f.suffix.lower() == ".mp4":
                change(video=base64.b64encode(f.read_bytes()).decode(), still="")
            else:
                change(still=exchange.bitmap(f.read_bytes()), video="")

    button(bar, "Background", lambda: protect(cover))
    hint("Tempo")
    tempo = tk.IntVar(value=int(doc.values.get("tempo", "120")))
    slider = tk.Scale(
        bar,
        variable=tempo,
        from_=40,
        to=240,
        orient="horizontal",
        bg=BG,
        fg=INK,
        highlightthickness=0,
    )
    slider.tempo = tempo
    slider.pack(side="left")
    tempo.trace_add("write", lambda *_: change(tempo=str(tempo.get())))
    for i in range(16):
        frame.grid_columnconfigure(i + 1, weight=1)
        tk.Label(frame, text=i + 1, bg=BG, fg=INK).grid(row=0, column=i + 1)
    for n, pitch in enumerate("C D E F G A B C5".split()):
        row = 8 - n
        frame.grid_rowconfigure(row, weight=1)
        tk.Label(frame, text=pitch, bg=BG, fg=INK).grid(row=row, column=0, padx=5)
        for i in range(16):
            key = f"n{i}.{n}"
            b = tk.Button(frame, relief="flat")

            def toggle(k=key, widget=b):
                value = "0" if doc.values.get(k) == "1" else "1"
                change(**{k: value})
                widget.config(bg=ACCENT if value == "1" else PANEL)

            b.config(command=toggle, bg=ACCENT if doc.values.get(key) == "1" else PANEL)
            b.grid(row=row, column=i + 1, sticky="nsew", padx=2, pady=2)
