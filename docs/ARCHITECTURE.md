# Runtime design

Both boot paths enter kernel/multiboot.asm. The OpenBerlyx kernel drives the framebuffer, input, timers, storage and RTL8139 interface. The desktop retains drawing surfaces for the wallpaper, windows and screen. The lower-left launcher searches native apps, installed local utilities and text documents. The date and status areas open separate panels. The legacy menu bar is off by default.

## berlyx-utils x86-64 ABI

abi/loader.c maps ELF64 executable and position-independent images, maps PT_INTERP, initializes arguments, environment and the auxiliary vector. The supplied musl interpreter loads BusyBox, the LuaJIT host and the OB tools executable. Each task has a user page table. User addresses are below 2 GiB and the shared user-frame pool starts at 208 MiB and expands when a larger firmware extent is available. Stack mappings are 512 KiB for commands and 128 KiB for the LuaJIT host.

kernel/gate.asm switches between kernel and user page tables, saves registers and FPU state, and handles SYSCALL, exceptions and timer traps. abi/entry.c dispatches berlyx-utils calls. abi/memory.c validates user copies page by page. abi/process.c schedules terminal processes and preserves shared open-file descriptions across fork. abi/signals.c builds x86-64 signal contexts and restores only user-level flags. abi/tty.c implements line and noncanonical terminal input and a small text grid.

abi/files.c translates descriptors and paths to the OB volume and immutable program images. Per-task descriptors can share pipes and sockets. abi/socket.c uses lwIP callbacks on the same core as the desktop. abi/report.c exports bounded process and device counters to the OB tools.

## Kernel services

The first half of the RAM-sized process table holds independent consoles, with its last console reserved for Luma. A stable console ID follows fork and exec, even when the user closes an earlier tab. BusyBox init occupies the last process slot. The scheduler polls daemon tasks even when the foreground console is idle. Each task carries a domain with credentials, groups, limits, timers and references to its mount and hostname namespaces. The kernel exports task counters through generated /proc entries and a bounded report interface.

The 512 MiB VM image reserves its first 144 MiB for boot code and its final 160 MiB for the optional EFI partition. The filesystem keeps two on-disk catalogues. Version 3 uses runs of 32 KiB allocation units for files of 32 KiB or more. The high bank bits store a one-based starting unit. The low bit selects one of two physical copies interleaved every 2 MiB from 224 MiB. The loader validates all ranges for collisions and converts old extent numbers on mount. After the first v3 commit older kernels cannot safely write the volume. Use a new virtual disk or a backup. Extended disks append paired banks after the original 512 MiB layout. Temporary files use a separate pool sized from firmware RAM. Generated device, process and temporary nodes share the path walker and are excluded from disk saves. The RAM device provides a bounded swap store. A swapped page table entry points to its slot until a fault or user copy brings the page back. The module dispatcher validates the exact bundled object before registering the device callback.

## GUI

The event layer in abi/gui.c checks drawing command counts and user pointers. The C host marshals primitive commands. gui/ob.lua owns layout, focus, editing and widget interaction. A submitted window waits in TASK_UI until input or configuration changes. Desktop refreshes can replay cached commands without calling the script. Rendering uses the existing OB framebuffer, text shaping, icons and LVGL software renderer.

All binaries share the same OB filesystem and network. Page separation alone does not provide a hardened sandbox. Trusted code includes the kernel, network stack, display server, file handlers and syscall translations.

The compositor records stacking order and individual window positions, redrawing visible windows back to front. The editor tracks UTF-8 byte boundaries for selection and uses measured pixel widths for wrapping. Scroll events go to the window under the pointer. The Store and three installable LuaJIT applications have independent clients. The browser runs a separate user program with a restricted syscall set. It uses QuickJS, a small DOM and a bounded display list. The desktop handles network requests, validates drawing commands and provides fallback text browsing. See abi/webpage.c, gui/web.c and gui/page.js.

The loader inflates immutable program images and the desktop wallpaper at boot. The SDK includes user-mode musl binaries, headers and Python modules. The compiler image combines a DEFLATE prefix with a bounded LZ4 block. A path hash table indexes the immutable ELF files and headers. Each process can use 128 page-table pages. For installed packages the loader expands OBZ1 files into length-checked ELF images. The kernel provides a restricted NetBSD download call for the guest's fix launcher.

Task Manager and obtop consume the same process snapshot in abi/activity.c. A termination request identifies a PID and process start time. The kernel checks both and the caller's credentials before acting. kernel/virtual.c checks CPU and firmware controls and attempts virtualization initialization only on the boot CPU.

drivers/usb.c implements OHCI control, interrupt and bulk transfers. abi/block.c translates partial sector operations on the removable disk and its primary MBR partitions. The drive program parses foreign media formats outside the kernel. drivers/audio.c queues signed stereo samples through an AC’97 DMA descriptor ring.


## Native execution and downloads

OB schedules bounded user thread contexts through one address space per process. Basic clone, thread-local storage, clear-child-TID and futex waits and wakes support the media port. The thread table has 24 slots including the leader. The normal process limit can reduce this further.

The HTTPS client owns one cooperative kernel stack. The desktop loop advances it in short slices. Guest syscalls sleep and resume by PID after a transfer. Model weights go directly to a firmware-validated RAM range above 1 GiB, separate from the normal 8 MiB download buffer. The CPU decoder runs on a second cooperative stack.

Luma occupies a dedicated LuaJIT client slot. fixpkg verifies its source archive before assembling the program. The kernel checks the assembled SHA-256 before granting the IDE terminal channel. Other source packages use the standard script client. The IDE runs trusted projects with the current user’s permissions.
