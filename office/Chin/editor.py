import tkinter as tk
from ..formats import exchange
from ..shell import BG, PANEL, INK, ACCENT


def mount(shell, doc, bar, frame, change, protect, hint):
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
