# Release verification

## Luma, native Bixie and packages

- Luma passed the supplied LuaJIT unit suite. Both the Store and Terminal installed Luma in QEMU. The IDE rendered its editor, reported two passing Counter tests, paused in Debug, incremented the preview and built Counter.obfix. Its terminal ran Git 2.56.1. Counter launched independently and retained its receipt after removing Luma. Remote Git operations were not verified.
- The 82 featured Store cards opened their detail dialogs and submitted install requests in the LuaJIT widget test. The list excludes the earlier built-in desktop utilities. This checks UI dispatch, not every program’s behavior.
- The guest tested `fix mpv`, the executable version and a local two-second H.264/AAC MP4. OB received 160 × 90 video frames and stereo PCM. QEMU used a silent audio backend. A GCC source test compiled Par with custom options and rejected an invalid option.
- The guest opened Bixie from Super+B, launcher search, the shelf, `bixie` and `/bin/bixie`. It verified the real 190M weights and generated “Paris.” for the capital of France. AC’97 capture could be enabled and disabled. Physical input, wake accuracy and speech intelligibility were not tested.
- tests/transfer.py served the full 381,093,344-byte checkpoint and the published Luma package from a loopback HTTPS test origin. OB opened Theropoda while downloading, verified the model and installed the package. Live public HTTPS access from the guest was not tested.
- tests/usb_tether.py obtained a DHCP lease and retrieved a 5 KB HTTP response over QEMU’s USB RNDIS device. tests/ncm.c checked iPhone datagram parsing and rejection of truncated or invalid blocks. Physical phones and CDC Ethernet adapters were not tested. Direct Wi-Fi association is unavailable.
- Installation to a fresh virtual disk preserved every kernel byte. The installed system installed jq through fix and evaluated an expression.

## Theropoda and Network Manager

- QEMU x86-64, 1920 × 1080. The desktop and editor-close tests covered Save, Discard, Cancel, Persian input, selections, deletion, comment toggling, duplication, indentation, undo and redo. A terminal test launched `theropoda`, inserted spaces with Tab on an empty line, saved a Python file and checked its commented bytes.
- tests/network_manager.py obtained a lease on QEMU user networking, requested renewal, disconnected and reconnected. The address disappeared from the panel and returned with the lease.
- tests/compositor.py checked drag, resize, frame reuse, accessibility and mirrored 60/120 Hz displays. These checks do not measure physical display latency.
- Installed from the hybrid ISO to a temporary disk, compared the installed kernel with kernel.bin, added the EFI partition and booted the installed disk. Installed jq through fix and evaluated 12 + 25.

## GCC and pkgsrc release

- In QEMU, tests/toolchain.py compiled and ran C with GCC and C++20 with G++ using iostream and vector. F4 Store search installed PNGCheck and its zlib dependency. Removal of zlib was refused while it was in use. The C++ executable, PNGCheck and the package receipts survived installation and reboot. Removing the dependent and its library then succeeded.
- In separate guest sessions, built FIGlet, Par, Pigz and Lzip. Lzip 1.26 used the guest C++ compiler. Pigz and PNGCheck linked the zlib 1.3.1 archive compiled by the guest. All 234 command suite checks passed during development.
- In a live network test the Store downloaded and built graphics/pngcheck. Additional tests installed archivers/lunzip from the Store catalog and sysutils/tree from Terminal using the general builder. The cloud test network required a CONNECT proxy and CA supplied through QEMU firmware settings. Neither is in the release image.
- Verified BIOS installation and a byte-identical disk round trip through EFI partition creation and removal. OVMF displayed the desktop at 1920 × 1080 from optical media and the installed disk. Verified persistence of administrator credentials on a copy of the shipped disk. The distributed disk opens first-time setup and has no preconfigured password.
- The release uses 1 GiB for the BIOS VM and 2 GiB for the OVMF VM. Coverage is limited to tested operations. The catalog includes untested packages. No physical hardware tests were performed.

## Previous native SDK and browser release

Rebuilt the BIOS and UEFI images from a clean source export. The kernel binaries differed only in BusyBox's build timestamp. All 234 checks in tests/commands.py passed in QEMU. The BIOS tests used 256 MiB and the OVMF tests used 512 MiB.

- tests/native_sdk.py installed FIGlet through the Store, built Par through Terminal, ran Python and Par, exercised interactive and batch obtop, opened Task Manager by name and shortcut, confirmed force termination and checked exit status 137. After F9 installation and reboot it ran FIGlet, checked the optional Tasks package and removed Par.
- A live test downloaded the NetBSD metadata and Par source from inside OB, verified the archive and compiled it. The test network required a CONNECT proxy and test CA supplied to QEMU. The release image does not include these settings.
- tests/webpage.py verified XHTML, centered CSS, an image, a click event and TypeScript and TSX execution over local HTTPS. tests/reader.py and tests/desktop.py also passed. Live tests rendered content from example.com, www.netbsd.org and wordpress.org. These checks establish basic rendering and interaction. Full site behavior, login and framework compatibility are unverified.
- Verified the installed disk matched the kernel, booted it with OVMF and BIOS, and checked administrator credential persistence using a disposable copy. Verified virtualization unavailable with VMX and SVM masked and AMD-V initialization under QEMU emulation. No Intel VT-x hardware or physical machine was tested.

## Earlier account roles and binary directories release

QEMU tests verified first-use root password enrollment, hidden input, rejected passwords, root access through su and dosu, return to UID 1000, permission denials, /bin and /usr/bin listings and execution. The installed disk was copied before setting a test password. After rebooting the copy, the same password opened a root-only file listing. The distributed image is unenrolled.

The BIOS suite and both OVMF boots passed after switching the IDE wait to an elapsed-time deadline. All 234 checks in tests/commands.py passed. An earlier installer run had stopped after confirmation without writing the disk. Physical hardware was not tested.

The separate host tool was tested with a local HTTP fixture, signed repositories and caches, real compilation and a NetBSD pkgsrc export of misc/figlet 2.2.5. The public package export required explicit unsigned mode. See fix/README.md for the scope of these tests.

## Earlier Text Editor checks (before Theropoda)

Tested the BIOS build with tests/editor_close.py and tests/desktop.py in QEMU. Verified Save and Discard, Ctrl+S, a prefilled filename, Cancel and Escape, empty and duplicate filename rejection, and a clean close. Opened a copy of the preinstalled disk, saved a draft, discarded subsequent edits and rebooted. Reading the file in Terminal returned only the saved version. Verified the installed kernel and EFI partition round trip.

## Previous compositor release (5801c4d)

The previous release was built from a clean source tree and tested on QEMU x86-64 with one virtual CPU. The BIOS tests use 128 MiB of memory. The OVMF tests use 512 MiB. No physical hardware was tested.

## Boot and desktop

- Booted the ISO and the installed disk with BIOS and UEFI. Compared the installed kernel with the compiled image and checked the EFI partition conversion in both directions. Verified file persistence, screenshot recovery and refusal to install on an occupied disk.
- Exercised launcher search, calendar, quick settings, split windows, overview, terminal tabs, Super, Alt+Tab, touch, screenshots, speaker output and the local Store. Checked English and Persian input with both modifier orders.
- Booted a copy of the preinstalled disk at 1920 × 1080. Opened the launcher and quick settings, then ran `uname`, `sh`, `id` and `exit` in Terminal.

## Commands

The build resolves all 235 names. The nine groups in tests/commands.py contain 234 shell checks. Each check can use multiple commands. Separate tests exercise vi, login, getty, sulogin, halt, poweroff and reboot. These tests cover representative operations. A successful status alone cannot establish that every option or hardware path works.

- Compared decoded and extracted files with the original after Base32, Base64, gzip, bzip2, ZIP, XZ and Zstandard round trips. Edited a file in BusyBox vi and read it back.
- Changed user and group records, checked password login in disposable VMs, tested hidden password entry and confirmed the expected UID. Exercised permissions, links, named pipes, locks, timers, process controls and hostname namespaces.
- Mounted tmpfs, changed roots, checked BerlyxFS, attached a loop file, froze and thawed writes, created a primary partition on /dev/ram0 and verified partition data through the parent device. Activated swap, evicted a patterned page with MADV_PAGEOUT and compared all 4,096 bytes after faulting it back in.
- Queried module metadata and dependencies, loaded the OB full driver, tested its write failure, then removed and reloaded it.
- Tested IPv4 and IPv6 loopback ping, DHCP client renewal, gateway ARP, a one-hop traceroute, HTTP through wget and nc, local DNS, WHOIS and NTP replies, and local logging. Checked that crond and udhcpd started. The DHCP server test does not verify lease delivery. The client tests do not establish public internet connectivity.

## Runtime

Loaded a static ELF program, a glibc position-independent executable and musl BusyBox. Exercised fork, exec, wait, memory mapping, file I/O, poll, TCP and UDP echo, timer preemption and a rejected attempt to access supervisor memory. Verified a compiled LuaJIT trace, two GUI windows, UTF-8 input, focus traversal and button activation.

See FEATURES.md for supported operations and hardware limits. BUILDING.md describes how to repeat the tests.

## Desktop and peripheral checks

- Before the coding toolbar replaced Markdown controls, tests/desktop.py saved and reopened English and Persian input, checked selection, forward deletion and five Markdown commands, installed and launched the three new apps, read a saved task and verified that the Store wheel returned to the same page.
- In tests/reader.py, used a temporary local TLS server to check a redirect, a 72-line page, a link and scrolling. This test does not establish compatibility with arbitrary websites.
- In tests/usb.py, exercised QEMU OHCI keyboard input, relative mouse motion, USB device enumeration, AC’97 output captured as varying PCM samples and byte-for-byte file transfers on disposable FAT16, FAT32, exFAT and ext4 images. Verified the ext4 volume with e2fsck. Checked an MBR partition with partprobe and lsblk. On XFS, tested a same-length replacement and readback of an existing file on a clean, non-reflink v5 image.

## Native compositor checks

- The host tests in tests/motion.c exercised spring reversal, clipping and occlusion, frame scheduling, quality changes, sRGB blending and the BT.2020 PQ mapping.
- The QEMU test in tests/compositor.py checked the framebuffer after dragging and resizing, verified the old position was cleared, toggled all three accessibility switches and compared the two 1920 × 1080 outputs. The 60 Hz primary and 120 Hz mirror showed pixel-identical images after settling. The browser test in tests/reader.py also checked a touch swipe and continued motion after release.
- During one 1080p drag test with software emulation, the terminal reported 90 surface reuses and 14 client rasterizations since boot. The last render cost 2.337 ms. The p99 submission interval was 19.364 ms over 84 motion intervals, above the 16.67 ms refresh budget. The counter recorded six late frames across all 110 submissions since boot. This emulated adapter used timer pacing because retrace was unavailable.
- With a settled desktop, the entire QEMU process consumed 0.44 CPU seconds in 12.00 seconds of wall time, about 3.7% of one host core. Screenshots at the beginning and end matched. The linked kernel sections including static storage totaled 113,887,030 bytes, down 1,119,616 bytes from fe2815a. This excludes video memory and host emulator overhead.
- Initial concurrent installation runs timed out after the confirmation screen. A UEFI suite retry also timed out at this stage. Separate runs on fresh disks passed the complete installation, EFI round trip and both OVMF boots. The cause of the intermittent timeout is unresolved.

See COMPOSITOR.md for the display backends and design targets. Physical vblank synchronization, VRR, HDR, color accuracy and input-to-photon latency require separate hardware tests.
