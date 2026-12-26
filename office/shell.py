import tkinter as tk
from tkinter import filedialog as files, messagebox as msg
from .core import APPS, Document

BG, PANEL, INK, ACCENT = "#15181e", "#22262f", "#e7eaf0", "#97d8c8"


def button(parent, text, action, active=False):
    b = tk.Button(
        parent,
        text=text,
        command=action,
        relief="flat",
        bd=0,
        bg=ACCENT if active else PANEL,
        fg=BG if active else INK,
        activebackground="#bfede2",
        padx=12,
        pady=8,
    )
    b.pack(side="left", padx=3)
    return b


class Shell(tk.Tk):
    def __init__(self, app):
        super().__init__()
        self.geometry("1000x690")
        self.minsize(820, 520)
        self.configure(bg=BG)
        self.docs = {name: Document(name) for name in APPS}
        self.tabs = {}
        top = tk.Frame(self, bg=BG)
        top.pack(fill="x", padx=20, pady=16)
        tk.Label(
            top, text="BerlyxOffice", bg=BG, fg=INK, font=("TkDefaultFont", 14, "bold")
        ).pack(side="left", padx=(0, 24))
        for name in APPS:
            self.tabs[name] = button(top, name, lambda a=name: self.select(a))
        bar = tk.Frame(self, bg=PANEL)
        bar.pack(fill="x")
        for label, action in [
            ("New", self.new),
            ("Open", self.open),
            ("Save", self.save),
            ("Save as", lambda: self.save(True)),
            ("Undo", self.undo),
            ("Redo", lambda: self.undo(True)),
        ]:
            button(bar, label, action)
        self.desc = tk.StringVar()
        self.desc.trace_add("write", self.describe)
        tk.Entry(
            bar,
            textvariable=self.desc,
            relief="flat",
            bg=BG,
            fg=INK,
            insertbackground=INK,
        ).pack(side="right", padx=16, ipady=5)
        tk.Label(bar, text="Description", bg=PANEL, fg=INK).pack(side="right")
        self.status = tk.Label(self, bg=BG, fg=ACCENT, anchor="w")
        self.status.pack(side="bottom", fill="x", padx=24, pady=12)
        self.body = tk.Frame(self, bg=BG)
        self.body.pack(expand=True, fill="both", padx=24, pady=(20, 0))
        self.protocol("WM_DELETE_WINDOW", self.quit_checked)
        for key, fn in [
            ("s", self.save),
            ("o", self.open),
            ("n", self.new),
            ("z", self.undo),
            ("y", lambda: self.undo(True)),
        ]:
            self.bind("<Control-" + key + ">", lambda e, f=fn: f())
        self.select(app)

    def describe(self, *_):
        if not self.loading:
            self.doc.change(description=self.desc.get())
            if self.preview:
                self.preview()
            self.update_title()

    def update_title(self):
        d = self.doc
        title = d.path.name if d.path else "Untitled." + d.ext
        self.title(("* " if d.dirty else "") + title + " — " + d.app)
        self.status.config(text=title + ("    •    Unsaved changes" if d.dirty else ""))
        for name, tab in self.tabs.items():
            tab.config(
                bg=ACCENT if d.app == name else PANEL,
                fg=BG if d.app == name else INK,
                text=name + (" *" if self.docs[name].dirty else ""),
            )

    def select(self, name):
        self.doc = self.docs[name]
        self.preview = None
        self.loading = True
        self.desc.set(self.doc.values.get("description", ""))
        self.loading = False
        for w in self.body.winfo_children():
            w.destroy()
        self.update_title()
        from .editors import mount

        mount(self, self.doc)

    def undo(self, redo=False):
        self.doc.step(redo)
        self.select(self.doc.app)

    def confirm(self):
        if not self.doc.dirty:
            return True
        choice = msg.askyesnocancel(self.doc.app, "Save changes before closing?")
        return choice is False or (choice is True and self.save())

    def quit_checked(self):
        for name, d in self.docs.items():
            if d.dirty:
                self.select(name)
                if not self.confirm():
                    return
        self.destroy()

    def new(self):
        if self.confirm():
            name = self.doc.app
            self.docs[name] = Document(name)
            self.select(name)

    def open(self):
        if not self.confirm():
            return
        d = self.doc
        path = files.askopenfilename(filetypes=[(d.app, "*." + d.ext)])
        if path:
            try:
                self.docs[d.app] = Document.open(d.app, path)
                self.select(d.app)
            except (ValueError, OSError) as e:
                msg.showerror("Open failed", str(e))

    def save(self, choose=False):
        d = self.doc
        path = None if choose else d.path
        path = path or files.asksaveasfilename(
            defaultextension="." + d.ext, filetypes=[(d.app, "*." + d.ext)]
        )
        if not path:
            return False
        try:
            d.save(path)
            self.update_title()
            return True
        except (ValueError, OSError) as e:
            msg.showerror("Save failed", str(e))
            return False
