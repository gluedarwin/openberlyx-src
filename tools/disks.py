"""OpenBerlyx disk image partition manager. Never mutates an input image."""
from pathlib import Path
import argparse
import struct

MIB = 1024 * 1024
START = 352 * MIB
END = 512 * MIB
ESP = struct.pack("<B3sB3sII", 0, b"\xfe\xff\xff", 0xef, b"\xfe\xff\xff",
                  START//512, (END-START)//512)


def read(path, size):
    p = Path(path)
    if not p.is_file() or p.stat().st_size != size:
        raise ValueError(f"Choose a regular {size//MIB} MiB image file")
    with p.open("rb") as src:
        data = src.read(size+1)
    if len(data) != size:
        raise ValueError("Input changed during read")
    return data


def inspect(data):
    if data[432:440] != b"OBNATIVE" or data[510:512] != b"\x55\xaa":
        raise ValueError("Expected an installed OpenBerlyx MBR")
    if data[446:462] == ESP and not any(data[462:510]):
        return True
    if any(data[446:510]) or any(data[START:]):
        raise ValueError("Unrecognized partition table or occupied spare area")
    return False


def save_copy(path, disk, esp=None):
    attached = inspect(disk)
    if esp is None and not attached:
        raise ValueError("This image has no EFI partition to remove")
    if esp is not None:
        if len(esp) != END-START or esp[510:512] != b"\x55\xaa" or b"BOOTX64 EFI" not in esp:
            raise ValueError("Expected the OpenBerlyx EFI FAT image")
    data = bytearray(disk)
    data[446:462] = ESP if esp else bytes(16)
    data[START:] = esp or bytes(END-START)
    with Path(path).open("xb") as dst:
        dst.write(data)


def gui():
    import tkinter as tk
    from tkinter import filedialog, messagebox, ttk
    root = tk.Tk()
    root.title("OpenBerlyx  /  Partitions")
    root.geometry("740x380")
    frame = ttk.Frame(root, padding=26)
    frame.pack(fill="both",expand=True)
    title = ttk.Label(frame,text="Select a stopped VM disk image",font=("TkDefaultFont",15,"bold"))
    title.pack(anchor="w")
    bar = tk.Canvas(frame,width=680,height=85,highlightthickness=0)
    bar.pack(pady=18)
    detail = ttk.Label(frame,text="Creates a new copy. The original file stays unchanged.")
    detail.pack(anchor="w")
    image = None
    def select():
        nonlocal image
        path = filedialog.askopenfilename(title="Open installed OpenBerlyx .raw")
        if not path:
            return
        try:
            candidate = read(path,END)
            has = inspect(candidate)
        except (ValueError,OSError) as e:
            messagebox.showerror("Cannot open",str(e))
            return
        image = candidate
        title.config(text=Path(path).name)
        bar.delete("all")
        bar.create_rectangle(0,0,465,85,fill="#175dba",width=0)
        bar.create_text(232,42,text="Reserved for OpenBerlyx   ·   352 MiB",fill="white")
        bar.create_rectangle(468,0,680,85,fill="#087f6a" if has else "#536681",width=0)
        bar.create_text(574,42,text=("EFI FAT" if has else "Free")+"\n160 MiB",fill="white")
        detail.config(text="MBR   /   512 MiB   /   "+("EFI partition at sector 720896" if has else "No EFI partition"))
        attach.config(state="normal",text="Replace EFI in copy" if has else "Add EFI to copy")
        detach.config(state="normal" if has else "disabled")
    def export(include):
        try:
            esp=None
            if include:
                src=filedialog.askopenfilename(title="Select the matching efi.img")
                if not src:return
                esp=read(src,END-START)
            dest=filedialog.asksaveasfilename(title="New disk image",defaultextension=".raw")
            if dest:
                save_copy(dest,image,esp)
                messagebox.showinfo("Saved",dest)
        except (ValueError,OSError) as e:
            messagebox.showerror("Cannot save",str(e))
    actions = ttk.Frame(frame)
    actions.pack(anchor="w",pady=22)
    ttk.Button(actions,text="Open image",command=select).pack(side="left")
    attach=ttk.Button(actions,text="Add EFI to copy",state="disabled",command=lambda:export(True))
    detach=ttk.Button(actions,text="Remove EFI from copy",state="disabled",command=lambda:export(False))
    for action in (attach,detach):action.pack(side="left",padx=7)
    ttk.Label(frame,text="Only the last 160 MiB and its partition entry change. Choose a new output filename.").pack(anchor="w")
    root.mainloop()


if __name__ == "__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input")
    parser.add_argument("--output")
    group=parser.add_mutually_exclusive_group()
    group.add_argument("--efi")
    group.add_argument("--remove-efi",action="store_true")
    args=parser.parse_args()
    if not any(vars(args).values()):
        gui()
    elif args.input and args.output and (args.efi or args.remove_efi):
        save_copy(args.output,read(args.input,END),read(args.efi,END-START) if args.efi else None)
    else:
        parser.error("supply --input --output and either --efi or --remove-efi")
