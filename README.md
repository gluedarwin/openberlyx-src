# OpenBerlyx

This x86-64 build boots the OpenBerlyx kernel. The dark desktop follows the current ChromeOS layout with a centered shelf, a five-column launcher, recent apps, calendar, quick settings and window overview. OpenBerlyx keeps its own applications, branding and wallpaper.

## Screenshots

These images show an earlier OpenBerlyx release.

![Desktop](docs/screenshots/09-desktop.png)

| Desktop and apps | Tools and settings |
| --- | --- |
| [![Port Store and browser](docs/screenshots/01-port-store-browser.png)](docs/screenshots/01-port-store-browser.png) | [![Browser and Files in split view](docs/screenshots/02-browser-files-split.png)](docs/screenshots/02-browser-files-split.png) |
| [![Terminal help](docs/screenshots/03-terminal-help.png)](docs/screenshots/03-terminal-help.png) | [![Built-in commands](docs/screenshots/04-terminal-busybox-list.png)](docs/screenshots/04-terminal-busybox-list.png) |
| [![Persian terminal input](docs/screenshots/05-terminal-persian.png)](docs/screenshots/05-terminal-persian.png) | [![App launcher](docs/screenshots/06-launcher.png)](docs/screenshots/06-launcher.png) |
| [![Persian text editing](docs/screenshots/07-text-editor-persian.png)](docs/screenshots/07-text-editor-persian.png) | [![LuaJIT widgets](docs/screenshots/08-luajit-widgets.png)](docs/screenshots/08-luajit-widgets.png) |
| [![Task Manager](docs/screenshots/10-task-manager.png)](docs/screenshots/10-task-manager.png) | [![obtop process monitor](docs/screenshots/11-obtop.png)](docs/screenshots/11-obtop.png) |
| [![Root access with su](docs/screenshots/12-root-password-su.png)](docs/screenshots/12-root-password-su.png) | [![Privilege elevation with dosu](docs/screenshots/13-root-password-dosu.png)](docs/screenshots/13-root-password-dosu.png) |

## Build from source

Open the directory containing this README and the root Makefile. Run `sh setup-debian.sh` on a Debian build machine to install prerequisites, then `make -j4 iso uefi`. See [build instructions](docs/BUILDING.md). The compiler packages belong in `vendor/gcc`. A source distribution should include all files in `vendor/gcc/SHA256SUMS`. The optional additional-apps repository is a separate tree.

## Start

Extract the entire product archive. Use QEMU for x86-64 with standard VGA, a single CPU, 2 GiB of RAM, and an emulated IDE disk. The included launcher sets these up. Keep the new 512 MiB disk separate from earlier images. This build changes the layout and cannot upgrade a 128 MiB installation in place.

- Run `sh run.sh` from the extracted product folder or `Run.cmd` with QEMU installed on Windows.
- Run `sh run.sh --live` for the ISO with temporary storage.
- Use `sh run.sh --uefi --live` with OVMF for the ISO. A BIOS disk needs an EFI partition added with `tools/disks.py` before using `--uefi` for disk boot. Set `OVMF_DIR` if the firmware files are outside /usr/share/OVMF.
- From the source tree, build first and use `sh tools/run.sh`.

For the first boot, finish setup with Enter three times. Click the circle at the far left or press Super. Super+Space also opens the launcher. Use Alt+Tab to switch between windows. Search for an application or text file, use arrows to select it and press Enter. Click the date to open the calendar. Click the clock for quick settings. Press F12 for overview, F2 for Terminal, F4 for the local Store or F5 for Settings. Both Alt+Shift and Shift+Alt change the keyboard layout.

## BerlyxOffice

Use the updated ISO or a fresh installation with the matching Office index. Press **F4** and choose **BerlyxOffice → Install**, or open Terminal and run

```sh
fix install berlyxoffice
berlyxoffice
```

The [additional-apps branch](https://github.com/gluedarwin/openberlyx-src/tree/OBports-pkgs/misc/berlyxoffice) carries the Rust source, build tools and license. The OS downloads verified application files on demand. The launcher and Store use the same installation. The suite includes document, spreadsheet, presentation, database, notebook and PDF editors. Its window and command line run on the OB user ABI. Rust compilation happens during package preparation. No host editor or file server is required.

Run `berlyxoffice eval 41+1` to test the CLI or `fix info berlyxoffice` for its files. Close the suite before `fix remove berlyxoffice`. Removal keeps documents and settings. The large-file pool scales with guest RAM and the dedicated disk. One file can use up to the largest contiguous free range minus one byte. Back up valuable data before changing releases. For an offline install stage the [payload files](https://github.com/gluedarwin/openberlyx-src/tree/OBports-pkgs/dist/berlyxoffice) under `/Home/berlyxoffice` and run `fix install --offline berlyxoffice`.

## Luma IDE

Use this release’s ISO or installed disk. Older images lack Luma’s event channel. Press **F4**, select **Luma → Install**, then open Luma from the launcher. Or press **F2** and run

```sh
fixpkg install luma
luma
```

![Luma running the Counter project on OpenBerlyx](docs/screenshots/luma.png)

Try **Tests**, **Debug** or **Run** with the starter project. **File → Install with Fix** writes a source package and installs it. Type `Counter` to open the installed project in its own LuaJIT window. To install a previously built project use `fixpkg install /Home/Counter.obfix`. Projects run with your user permissions. Only open code you trust.

The [additional packages branch](https://github.com/gluedarwin/openberlyx-src/tree/OBports-pkgs/devel/luma) contains the IDE source, tests and packager. `fixpkg install luma` builds the release’s verified source snapshot offline. `fixpkg install --online luma` fetches the matching package from GitHub. `fixpkg rm luma` keeps project directories and separately installed programs. The IDE has its own command slot.

## Bixie

Press **Super+B**, click the dotted orb, or type `bixie` in Terminal. Try `open files`, `network status` or `list documents`. Native desktop controls are available immediately.

Press **Super+B** or **Ctrl+Alt+B**. The model menu offers seven sizes from 190M to 32B and a separate English voice download. Use **Talk** for a question or **Mic** to train wake phrases. Speech recognition, synthesis and inference run inside OB. See [setup, RAM requirements and test coverage](docs/BIXIE.md).

## Window manager

Drag a window by its title bar. Drag the bottom-right corner to resize it. Move the pointer to the top edge to maximize or to a side edge to preview a split. Release to apply it. Use F12 for an overview with live previews. F5 → Accessibility offers Reduce motion, Reduce transparency and Increase contrast. In the browser, editor and terminal, swipe vertically on a VirtIO touchscreen or use the wheel.

Run `compositor` at the desktop Terminal prompt for timing, frame reuse and scanout statistics. Try `OB_MIRROR_HZ=120 sh run.sh` with a QEMU build supporting secondary-vga to attach a second virtual display. Both displays show the same desktop. The 60 Hz primary and the mirror have separate presentation schedules.

See docs/COMPOSITOR.md for the rendering paths, test procedure and limitations. Virtual display timings do not establish physical input latency or panel behavior.

## Commands

Type commands directly in Terminal. Use `commands 1`, `commands 2` and `commands 3` for the three sections of the inventory. The release includes a tab-separated command list with the default executable provider. OpenBerlyx also handles some names directly, such as power controls, `taskmng`, bare `install` and clearing the terminal.

    echo hello > note
    cat note
    wc -c note
    sh -c 'cat note | tr a-z A-Z'
    vi note
    zip files.zip note
    unzip -l files.zip
    zstd note
    zstdcat note.zst
    ip addr
    vmstat
    sh

Enter `exit` to leave the shell. Use Ctrl+C to stop the foreground process. In vi, use Escape and `:wq` to save and exit. Give the terminal time to return to the folder prompt before entering the next command. Use the shell for scripts, pipelines and shell expansion.

The 235-command list now uses `obtop` in place of `top`. Read docs/FEATURES.md for supported operations and hardware limits.

## System files and administrator access

Press F1 and choose **System /**, **/bin** or **/usr/bin** in Files. Both binary paths expose the same embedded programs. A group of commands with the same size often shares one BusyBox or OB tools executable. Try `ls /bin | grep dosu` or `cd /usr/bin`, then `ls -l busybox`.

The desktop runs as `ob` (UID 1000). On a fresh disk, open Terminal with F2, type `su` and set the root password twice. The first command only enrolls the password. Do this before sharing access to the VM. Repeat `su` to start an administrator shell and use `exit` to leave it. Use `dosu` for just one command. Enter the root password at the hidden prompt each time.

    id
    dosu mkdir /root/example
    dosu sh -c 'echo hello > /root/example/note'
    dosu cat /root/example/note
    id

The desktop stays unprivileged while an administrator shell runs. Use `dosu vi /etc/filename` for a protected text file. Live ISO sessions lose new passwords and files on reboot. Use the included disk for persistence.

## Native packages and programming

F2 opens Terminal. The desktop account can install packages under /Home/.fix. Use the supplied disk to keep builds across restarts.

    gcc --version
    g++ --version
    fix ls
    fix find mpv
    fix mpv
    mpv --version
    fix rm mpv
    fix install graphics/pngcheck
    fix info pngcheck
    pngcheck -h
    fix install lzip
    lzip --version
    fix search lunzip
    fix install archivers/lunzip
    fix install sysutils/tree
    tree /Home
    fix remove pngcheck zlib

The Store opens with F4. Search by name or enter a full category/package. Select a card for details. **Install** uses bundled files when available. Online source builds fetch pkgsrc metadata and upstream source online. The catalog lists 19,358 NetBSD paths. Compatibility depends on the recipe, dependencies and available system calls. Builds run in Terminal and can take several minutes under CPU emulation.

FIGlet, Par, PNGCheck, Pigz, zlib and Lzip have bundled sources. PNGCheck and Pigz pull in zlib automatically. To refresh an online source, use `fix install --online graphics/pngcheck`. The NetBSD Makefile and distinfo come from the NetBSD/pkgsrc mirror on GitHub. The source archive comes from cdn.netbsd.org. The guest checks the archive size and both SHA512 and BLAKE2s digests before compilation. Only install trusted code.

GCC and G++ 15.2.0, libstdc++, GNU Binutils, GNU Make, bmake and CPython 3.12 run through OB's x86-64 ELF interface. `cc` and `c++` use GCC and G++. TinyCC remains available as `tcc`. The binaries come from musl builds. No host compiler or package service participates in guest builds. Try `gcc -o hello hello.c` or `g++ -std=c++20 -o hello hello.cpp`.

Browser and package downloads show progress under the notification bell. One HTTPS transfer runs at a time. Use `fix mpv` to install the bundled mpv 0.36.0 package. Its FFmpeg build supports selected local files and sends video to Terminal and audio to /dev/dsp. Rebuilding mpv with Meson inside OB is unavailable.

The guest builder reads a subset of pkgsrc and make syntax for small C and C++ projects. Packages requiring unsupported make rules, threading, extra languages, large sources or complex build systems may fail. See fix/README.md in the source release. Python also has a reduced set of extension modules.

## Task Manager and obtop

Press F7 or Super+Esc, or type `taskmng`. Select a process and confirm Force terminate to stop an eligible task. PID 1 and other users' processes are protected. Desktop panels share the kernel and appear under Windows. Storage counts allocated filesystem slots. GPU figures measure display memory and show a percentage when the driver knows VRAM capacity. The software renderer has no GPU engine usage counter.

Run `obtop` for a live monitor. Select with the arrows. Sort by CPU, memory, I/O, CPU time or PID with c, m, i, t or p. Use r to reverse, v for file counters, + or - for the refresh period, brackets to change priority and k then y to end a process. Press q to exit. Use `obtop -b -n 1` for a single snapshot.

## Installer and virtualization

F9 opens Disk, Date & time and Packages. Use a blank, dedicated virtual disk for installation. The installer cannot edit arbitrary partitions. Choose optional desktop applications before installing. Source packages build in Terminal. Return with F9.

Check `fetch` or F8 for virtualization status. On the boot CPU the kernel checks firmware permission and processor support before trying Intel VT-x or AMD-V initialization. It leaves firmware lock bits alone. This release has no guest execution interface or VM manager.

## Programs and GUI

Use `berlyx-utils` to list imported images, `berlyx-utils program` to start an imported ELF file and `busybox sh` to launch the included shell. The translator handles a subset of the berlyx-utils x86-64 ABI. CPU instructions run directly in guest user mode. There is no secondary operating system.

Run `gui` for the LuaJIT widget example. Run `gui example.lua` to open a project from your current directory. The Store and example use this toolkit. The desktop compositor and original built-in applications still use C and LVGL. See docs/TOOLKIT.md for a small working example.

Use a disposable VM and trusted programs. This is experimental system software. The dedicated VM image stores local files, and programs can change them. Back up the image before testing.

## Desktop and writing

Drag a title bar to move a window. Click an exposed window to bring it forward. The split button at the upper right tiles two windows. Use the wheel in Files, Browser, Terminal, Theropoda and the Store. F3 or `theropoda` in Terminal opens the editor. The `edit` alias still works. Drag through text, press Shift with the arrows or use Ctrl+A to select. Backspace removes the previous character and Delete removes the next one. Either removes a selection. After the initial delay, holding Alt with Backspace changes the repeat interval from 40 to 16 ms.

Theropoda wraps English and Persian using the rendered line width. Ctrl+S saves an existing file in place or asks for a name in Documents. Closing a modified buffer offers Save, Discard and Cancel.

| Coding task | Shortcut |
| --- | --- |
| Duplicate a selection or the current line | Ctrl+D |
| Toggle comments on nonblank lines | Ctrl+/ |
| Insert four spaces or indent selected lines | Tab |
| Indent or outdent whole lines | Ctrl+] or Ctrl+[ |
| Outdent | Shift+Tab |
| Undo or redo within the last 16 edits | Ctrl+Z or Ctrl+Y |

Enter copies indentation and adds a level after `{` or `:`. Comments use `--` for Lua and SQL, `#` for Python, shell, Ruby, YAML, TOML and Makefile, and `//` otherwise. Basic highlighting recognizes common keywords, numbers, quoted text and comments on ASCII rows. Multilingual rows retain their shaping in a single color.

F6 opens Network Manager. Connect requests an Ethernet lease. Renew lease asks the DHCP server to refresh it. Disconnect releases it and stops the interface. The panel reports the RTL8139 address, subnet, gateway, DNS and packet counters. A detected USB tether takes priority over RTL8139. Selected RNDIS Wi-Fi adapters can scan and join open or WPA2 Personal networks. Phone support depends on the USB controller and tethering protocol. See [USB network support](docs/BIXIE.md#networking).

The launcher, shelf and popups blend the desktop beneath them at full resolution. Enable Reduce transparency in Settings → Accessibility for opaque panels.

When closing a modified document, choose Save to enter or confirm the file name, then press Save or Enter. Keeping the existing name updates the original. A new name creates a file in Documents. Discard closes immediately without writing. Cancel or Escape keeps the document open.

Use Ctrl+L for an address, Ctrl+R to reload and Page Up or Page Down to scroll. Try `web www.netbsd.org`. The browser lays out HTML and XHTML with a subset of CSS, images and links. QuickJS runs basic scripts against a small DOM. Explicit TypeScript, JSX and TSX script tags use Sucrase and Preact. PHP and WordPress run on the server and send markup to the browser. Complex CSS, cross-origin assets, modern application frameworks, login flows and interactive forms can fail. A text reader remains available as a fallback. Use trusted test pages and avoid private accounts.

The Store features 83 packages, including BerlyxOffice, Luma, 71 native ELF options, nine bundled C/C++ source ports and an online source build. Searches can also return unported NetBSD paths. See docs/workloads.tsv for workload results and docs/ports-results.tsv for installation results. Run `fix install tree` and `fix run tree --version`. Use `fix install --online sysutils/tree` to explicitly request a source build. The ELF route publishes an executable command in /Home/.fix referencing a read-only program and shared libraries in the OS image. Removing it unpublishes the command. No VM is involved inside the guest. Use `fix info NAME` for library requirements.

## Parallel terminal sessions

Press F2 to open Terminal. Use Ctrl+T or the plus button to open a tab. After four tabs, use the arrows to switch between groups. The kernel sizes its process and console tables from available application RAM at boot. Each numbered tab has its own working directory, command history, terminal settings, input and foreground process tree. For example, leave `python3 -i` open in the first tab, start `obtop` in the second, and run `fixpkg build par --offline --profile=size` in the third. Click the numbered buttons to switch. Use `q` to quit obtop. Closing a tab ends its foreground job.

The scheduler shares one CPU and twelve process slots among the four consoles, Luma, init and child processes. The disk, user files and network resources remain shared. Run one package installation at a time. There is one terminal video surface.

## Storage and task sizing

Use `OB_RAM_MB=2048 OB_DISK_MB=576 sh run.sh --install` in a fresh directory with the ISO and launcher. This creates a sparse NewDisk.raw with a 96 MiB persistent large-file pool. Use the same RAM or more on later boots. Existing images are never resized. A dedicated 512 MiB disk retains its 64 MiB pool. Each additional 4 MiB adds 2 MiB of file capacity and 2 MiB of recovery data. Live sessions without a disk use RAM for both pools.

The kernel checks the firmware memory map and reserves space for the boot payloads. Extra file and process memory can occupy an unloaded Bixie model region. Boot with OB_MODEL to reserve a specific model first. The kernel refuses to mount a disk whose pool exceeds available backing RAM. The current contiguous layout supports up to 2046 MiB per pool and still has 1024 filesystem nodes shared with system entries. A write needs space for a trailing byte. Use backups and disposable test disks.

Each 2 MiB of application RAM budgets one process slot. Half the slots, less one for Luma, can host terminal sessions. Jobs still share a single CPU and the guest page allocator. Each address space is below 2 GiB. Resource monitors return up to 512 rows. The serial boot log gives the actual process and tab counts.

## Rust and Cargo

The optional Rust 1.101.0 developer SDK needs 4 GiB of guest RAM. Prepare the verified upstream toolchain once on the build machine. It is read-only at boot. Compilation and linking run in the OB guest.

```sh
python3 tools/rust_sdk.py
OB_RUST="$PWD/build/rust/Rust.ob" sh tools/run.sh --live
```

In the guest, use `cargo new --vcs none hello`, `fix build hello/Cargo.toml` and `fix run hello`. For a single file use `fix build /Home/sample.rs --profile=size`. Cargo uses offline dependencies. The developer image occupies the memory region used by the 1.5B Bixie model.

`fix build berlyxoffice` selects the workspace in `/Home/berlyxoffice`, requests its locked `ob` profile and only publishes after a successful Cargo build. If the local manifest is absent, it reads the optional workspace mounted at `/usr/src/berlyxoffice`. To prepare that read-only source image from the additional-apps checkout and boot it, run

```sh
python3 tools/office_source.py ../OBports-pkgs/misc/berlyxoffice
OB_RUST="$PWD/build/rust/Rust.ob" OB_OFFICE="$PWD/build/rust/OfficeSource.ob" sh tools/run.sh --live
```

The standard image cannot hold all the registry dependencies and the build output. Use `fix install berlyxoffice` for the precompiled download. A full in-guest Office build is still unsupported.

## Custom builds on OB

Use `fix build` or `fixpkg build` to compile a supported source port or a single C or C++ file with the guest compiler. The executable is installed per user and can be run or removed like a package.

```sh
fix build par --offline --profile=size --define=TEST=1
fix build /Home/hello.cpp --profile=debug --std=c++17
fix info hello
fix run hello
fix remove hello
```

Profiles are `release` (default -O2), `size` (-Os) and `debug` (-Og -g -Wall). Explicit options without a profile replace the default. Use `--extra`, `--werror`, `--pedantic`, `--frame-pointer` and `--undef=NAME` for additional controls. The validated compiler options are installed with the receipt and shown by `fix info`. A local source filename determines the command name. Compiled Rust packages such as BerlyxOffice use a separate release build and reject C/C++ flags.

Run `fixpkg install par --offline --opt=s --define=TEST=1`. The same options work with `fix install`. Choose optimization 0, 1, 2, 3, s or g. Use `--debug` for unstripped symbols, `--warnings` for -Wall, `--std=c11` or `--std=c++17` to choose a language standard, and `--static` only where archives exist. Repeat `--define=NAME=value` for simple numeric or identifier macros. Options pass directly to GCC or G++ without a shell. They force a source build for the requested package and leave dependency settings unchanged. Custom build systems still require recipes. A compiler option cannot make a missing library available.

Put one package and its options per line in /Home/fix.conf and run `fixpkg sync`. Entries with explicit options rebuild on each sync. Store installs use defaults.

## Optional VM devices

In the product directory, set OB_AUDIO to a QEMU audio backend such as alsa for AC’97 playback. The Windows launcher accepts OB_AUDIO=dsound. Run `beep` in Terminal. This tests analog output through the VM audio backend. Physical headphone jack routing depends on your host and hardware.

The shell launcher accepts OB_HID=1 for a USB keyboard and mouse. Set OB_USB to the path of a disposable raw media image before starting the VM. The guest has write access to this image. Use only a trusted, clean, unmounted copy. Keep a backup.

    OB_HID=1 OB_USB=./test.raw sh run.sh --live

At the desktop Terminal enter `su` and then try the following commands on a supported FAT or ext4 volume.

    lsusb
    lsblk
    drive ls /
    echo hello > sample
    drive put sample /hello.txt
    drive get /hello.txt copy
    cmp sample copy
    exit

See docs/FEATURES.md for supported media layouts and XFS restrictions.

### Reproducing the native package checks

With the ISO built and QEMU, Pillow and Python available, run `python3 tests/workloads.py`. The guest invokes fix and runs the installed commands. Set OB_ONLINE=1 to include fetching, compiling and testing lunzip. Set OB_ONLY to a space-separated list of catalog paths for a subset. Run `python3 tests/interactive_ports.py` for keyboard tests and `python3 tests/curses_ports.py hexedit nudoku moon-buggy` for source builds and screenshots. The Store Lua test checks button routing separately.

The workload report covers one small task per tested command. Some checks only inspect headers, configuration or output substrings. They do not establish full feature coverage. A failed probe can also reflect an invalid test case or missing data, particularly for calcurse, tig and wget. The build-blocked rows retain the earlier installation errors. They were not rerun in this pass.
