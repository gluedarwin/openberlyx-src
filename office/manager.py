"""The manager never opens a document in its own process."""

import subprocess
import sys
import tkinter as tk
from tkinter import messagebox
from .core import APPS
from .sessions import sessions, request
from .shell import BG, PANEL, INK, ACCENT, button

DESCRIPTIONS = {
    "Kesh": ("Drawing", "#c590e2"),
    "Khoon": ("Music sequencer", "#ff92a6"),
    "Chin": ("Spreadsheet", "#76d5a2"),
    "Nevis": ("Word processor", "#91baff"),
    "Neshoon": ("Presentations", "#ffb677"),
    "Vizi": ("Web design", "#83dbdd"),
}


class Manager(tk.Tk):
    def __init__(self):
        super().__init__(className="BerlyxOffice")
        self.title("BerlyxOffice")
        self.configure(bg=BG)
        self.geometry("810x600")
        self.minsize(720, 540)
        self.rows = {}
        self.processes = {}
        head = tk.Frame(self, bg=BG)
        head.pack(fill="x", padx=30, pady=22)
        tk.Label(
            head, text="BerlyxOffice", font=("TkDefaultFont", 21, "bold"), fg=INK, bg=BG
        ).pack(side="left")
        self.summary = tk.Label(head, bg=BG, fg=ACCENT)
        self.summary.pack(side="right")
        for name, (purpose, color) in DESCRIPTIONS.items():
            row = tk.Frame(self, bg=PANEL)
            row.pack(fill="both", expand=True, padx=28, pady=4)
            tk.Label(
                row,
                text=name[:2],
                font=("TkDefaultFont", 14, "bold"),
                bg=color,
                fg=BG,
                width=3,
                pady=5,
            ).pack(side="left", padx=12)
            tk.Label(
                row,
                text=name,
                anchor="w",
                width=11,
                font=("TkDefaultFont", 12, "bold"),
                bg=PANEL,
                fg=INK,
            ).pack(side="left")
            tk.Label(row, text=purpose, bg=PANEL, fg=INK).pack(side="left")
            controls = tk.Frame(row, bg=PANEL)
            controls.pack(side="right", padx=12)
            state = tk.Label(controls, bg=PANEL, fg=ACCENT)
            state.pack(side="left", padx=10)
            launch = button(controls, "Open", lambda n=name: self.launch(n), True)
            close = button(controls, "Close", lambda n=name: self.close(n))
            self.rows[name] = state, launch, close
        tk.Frame(self, height=22, bg=BG).pack()
        self.refresh()

    def launch(self, name):
        active = sessions()[name]
        if active:
            request(active[0], "focus")
        elif name not in self.processes or self.processes[name].poll() is not None:
            try:
                self.processes[name] = subprocess.Popen(
                    [sys.executable, "-m", "office." + name]
                )
            except OSError as e:
                messagebox.showerror(name, str(e))

    def close(self, name):
        for path in sessions()[name]:
            request(path, "close")

    def refresh(self):
        active = sessions()
        self.summary.config(
            text=f"{sum(map(bool,active.values()))} of {len(APPS)} running"
        )
        for name, (state, launch, close) in self.rows.items():
            child = self.processes.get(name)
            if child and child.poll() is not None:
                del self.processes[name]
                if child.returncode:
                    messagebox.showerror(name, f"Exited with status {child.returncode}")
            count = len(active[name])
            state.config(
                text=(
                    "Running"
                    if count
                    else "Starting" if name in self.processes else "Ready"
                )
            )
            launch.config(text="Focus" if count else "Open")
            close.config(
                text="Close all" if count > 1 else "Close",
                state="normal" if count else "disabled",
            )
        self.timer = self.after(600, self.refresh)

    def destroy(self):
        self.after_cancel(self.timer)
        super().destroy()
