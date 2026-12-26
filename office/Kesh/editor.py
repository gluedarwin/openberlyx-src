import tkinter as tk
import json
from .. import render
from ..shell import BG, INK


def mount(shell, doc, bar, frame, change, protect, hint):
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
    canvas = tk.Canvas(frame, width=640, height=400, bg="white", highlightthickness=0)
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
