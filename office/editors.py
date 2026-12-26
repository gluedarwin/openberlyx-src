"""Desktop adapters. Project fields contain data only."""

import base64
import json
from pathlib import Path
import tkinter as tk
from tkinter import filedialog as files, messagebox as msg
from .shell import BG, PANEL, INK, ACCENT, button
from .core import atomic
from .formats import exchange
from . import render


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
        shell.docs[app] = new
        shell.select(app)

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

    if app == "Kesh":
        color = tk.StringVar(value="#21334b")
        size = tk.IntVar(value=5)
        for c in ["#21334b", "#296add", "#098569", "#cc4060", "#f7ad38", "#ffffff"]:
            tk.Radiobutton(
                bar,
                variable=color,
                value=c,
                indicatoron=False,
                bg=c,
                selectcolor=c,
                width=3,
                relief="raised",
            ).pack(side="left", padx=4)
        tk.Scale(
            bar,
            from_=1,
            to=32,
            variable=size,
            orient="horizontal",
            bg=BG,
            fg=INK,
            highlightthickness=0,
        ).pack(side="left")
        canvas = tk.Canvas(
            frame, width=640, height=400, bg="white", highlightthickness=0
        )
        canvas.pack()
        if doc.values.get("bitmap"):
            from PIL import ImageTk

            canvas.photo = ImageTk.PhotoImage(render.background(doc.values))
            canvas.create_image(0, 0, image=canvas.photo, anchor="nw")
        paths = list(render.strokes({"strokes": doc.values.get("strokes", "[]")}))
        for c, w, xy in render.strokes(doc.values):
            canvas.create_line(*xy, width=w, fill=c)
        points = []

        def begin(e):
            points[:] = [e.x, e.y]

        def drag(e):
            if not points:
                return
            x, y = points[-2:]
            points.extend([min(639, max(0, e.x)), min(399, max(0, e.y))])
            canvas.create_line(x, y, *points[-2:], fill=color.get(), width=size.get())

        def finish(e):
            if not points:
                return
            drag(e)
            paths.append([color.get(), size.get(), points[:]])
            change(strokes=json.dumps(paths))
            points.clear()

        canvas.bind("<Button-1>", begin)
        canvas.bind("<B1-Motion>", drag)
        canvas.bind("<ButtonRelease-1>", finish)
    elif app == "Chin":
        total = tk.StringVar()

        def update():
            numbers = []
            for k in exchange.cells():
                try:
                    numbers.append(float(doc.values[k]))
                except (ValueError, KeyError):
                    pass
            total.set(f"{len(numbers)} numeric cells     Sum {sum(numbers):g}")

        tk.Label(bar, textvariable=total, bg=BG, fg=ACCENT).pack(side="right")
        for i, c in enumerate("ABCDEFGH", 1):
            tk.Label(frame, text=c, bg=BG, fg=ACCENT).grid(row=0, column=i)
            frame.grid_columnconfigure(i, weight=1)
        for r in range(1, 13):
            tk.Label(frame, text=r, bg=BG, fg=INK).grid(row=r, column=0, padx=5)
            frame.grid_rowconfigure(r, weight=1)
            for i, c in enumerate("ABCDEFGH", 1):
                key = c + str(r)
                var = tk.StringVar(value=doc.values.get(key, ""))
                entry = tk.Entry(
                    frame,
                    width=6,
                    textvariable=var,
                    relief="flat",
                    bg=PANEL,
                    fg=INK,
                    insertbackground=INK,
                )
                entry.var = var
                entry.grid(row=r, column=i, sticky="nsew", padx=1, pady=1)
                var.trace_add(
                    "write", lambda *_, v=var, k=key: (change(**{k: v.get()}), update())
                )
        update()
    elif app == "Khoon":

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

                b.config(
                    command=toggle, bg=ACCENT if doc.values.get(key) == "1" else PANEL
                )
                b.grid(row=row, column=i + 1, sticky="nsew", padx=2, pady=2)
    else:
        if app == "Neshoon":
            hint("Separate slides with --- on its own line")
        if app == "Vizi":
            hint("Description is the page heading. Each line becomes a paragraph.")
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
        if app in ("Neshoon", "Vizi"):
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
            for i, page in enumerate(
                (
                    render.slides(doc.values)
                    if app == "Neshoon"
                    else [doc.values.get("text", "")]
                ),
                1,
            ):
                preview.insert(
                    "end",
                    (
                        f"Slide {i}"
                        if app == "Neshoon"
                        else doc.values.get("description", "") or "Page"
                    )
                    + "\n\n",
                    "title",
                )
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
