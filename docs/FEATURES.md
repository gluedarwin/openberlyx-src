# Commands on the OpenBerlyx kernel

The build checks 235 names against the compiled applets and OB utility table. BusyBox 1.37.0 provides 199, obtools provides 34, ash provides `ulimit` and `obtop` is a separate executable. The desktop also handles `taskmng`, bare `install` and power controls. Use `sh` for shell expressions and scripts. Run `obtop -b -n 1` for one sample.

## Accounts and processes

The desktop belongs to `ob` (UID 1000). On a fresh disk the first console invocation of `su` or `dosu` starts root password enrollment and returns without executing the requested command. Whoever has console access first can choose that password. Enroll it before sharing access. Subsequent invocations verify the root password against /etc/shadow. No credentials are cached. An explicitly locked account stays locked. The ob login password starts locked. An administrator can set it using `passwd ob`.

The embedded `dosu` verifier accepts commands from Terminal or a console shell. It clears the incoming environment, fixes PATH to /bin and /usr/bin and disables echo during authentication. It uses one root password and has no per-command allowlist. Use `dosu sh -c 'command > /protected/path'` for privileged redirection. Regular applications cannot gain privileges by setting a file mode. The administrator role covers account changes, protected storage and privileged system calls. Shells retain the local session's power, network preferences and dedicated blank-VM installation controls. This experimental VM still assumes a trusted local console.

Files and Theropoda check permissions for ob independently of the foreground process. Both /bin and /usr/bin list embedded images and applets without allocating one filesystem slot per executable. They are read-only views, including for root. The guest's `fix` uses the embedded CPython executable and C toolchain. It installs user executables in /Home/.fix.

BusyBox init runs as PID 1. The terminal has seven additional process slots. The kernel supports fork, exec of registered binaries, wait, sessions, groups, signals, scheduling priorities, pipes, FIFOs, file locks and selected resource limits. Only one terminal job group can own input at a time. Terminal tabs keep independent histories and directories. Daemons and pipelines consume process slots and share a 208 MiB user page pool. The script and Store windows have separate task records.

`ps`, `lsof`, `iotop` and `vmstat` show snapshots. The single CPU scheduler gives runnable tasks bounded slices based on their priorities. Scheduling policies, resource enforcement, signal handling, /proc, /sys and terminal escape sequences have partial implementations.

## Storage

BerlyxFS stores file metadata, owners, permission bits and links on the dedicated VM disk. Small files use 32 KiB slots. Each of the persistent volume and /tmp has 32 additional slots for files up to 2,097,151 bytes. Theropoda and removable media transfers retain their smaller limits. Keep test archives small. The OB ZIP writer stores regular files. The XZ and Zstandard compressors accept one input and retain it. `file` uses signatures, `join` uses the first whitespace-separated field and `getconf` and `prlimit` support selected queries.

- `mount` supports tmpfs and bind mounts. Mount and hostname namespaces can be copied and entered. `pivot_root` works within a private mount namespace. `switch_root` creates a private mount namespace, changes the command's root and executes the program. The registered /bin images remain accessible. The desktop and its boot volume stay in place.
- `fdisk` and `partprobe` can operate on the 2 MiB /dev/ram0 disk and its four primary MBR slots. /dev/loop0 maps a regular file. The installer alone writes boot sectors on the dedicated virtual IDE drive. Never supply a physical disk.
- `mkswap` and `swapon` can dedicate /dev/ram0 to paging. This uses reserved RAM. `swapoff` requires all paged-out frames to be restored or freed first. Use a fresh guest before switching between partition and swap experiments.
- `fsck -n /` validates the active BerlyxFS catalogue without repair. `fsfreeze` gates writes to the volume. `fstrim` clears unused memory slots. It does not issue SSD discard commands.
- The module loader accepts the bundled OpenBerlyx module `full.ko`. As administrator, try `modprobe full`, `lsmod`, `echo test > /dev/full`, then `modprobe -r full`. A write to /dev/full should fail with a space error. Third-party kernel modules are unsupported.

## Networking and hardware

The RTL8139 driver and lwIP support the emulated Ethernet interface, DHCP, ARP, TCP listeners and clients, UDP, ICMP and IPv6 loopback. `ifup eth0`, `ifdown eth0`, `ifconfig eth0 up` and `udhcpc -i eth0 -q` use the OB network controller. `ip`, `netstat` and `route` provide selected interface or routing queries. `sntp` queries an IPv4 time server. Run `syslogd -n -L` for local logging. Internet access depends on the VM network and DNS configuration. There is no general netlink or unrestricted packet-socket implementation.

The OHCI driver enumerates directly connected devices during startup. The tested QEMU configuration uses USB HID input and one USB mass storage device with 512-byte sectors. `lsusb` reads device records. `lsblk` shows the disk and recognized primary partitions. There is no hotplug, hub, EHCI or xHCI driver. Radio control remains unsupported. `rfkill list` has no radio to report. Use the installer only with the prescribed QEMU virtual disk.

The ICH AC’97 driver supports analog PCM playback via /dev/dsp at 48 kHz, stereo, signed 16-bit little-endian. The driver has no microphone capture, HD Audio or physical jack detection. The PC speaker remains available for tones without AC’97.

## USB file transfer

Use a disposable disk image and a trusted local administrator. The guest tool `drive` accesses /dev/sda from a user process. These are individual file transfers. USB volumes do not become part of the desktop file tree. Always let a transfer finish and shut down the guest before accessing an image externally. There is no concurrent mount protection.

- `drive ls /directory`, `drive get /file local` and `drive put local /newfile` support FAT16, FAT32, exFAT and a subset of ext4. Use new destinations and files up to 32,767 bytes. The tested ext4 format omits metadata_csum_seed and orphan_file. Ext4 supports a whole disk or the first primary MBR partition of type 83. Writes require a clean filesystem.
- XFS support covers a whole-disk v5 filesystem with 4 KiB blocks, 512-byte inodes and sectors, a short-form root directory, an internal log and no reflinks. Use `drive ls /` or `drive get /existing local`. For a small, single-extent regular file with one link, `drive replace local /existing` writes exactly the original length in place. It cannot create or resize files. It does not update timestamps or replay the journal. Only use a cleanly unmounted test copy. An interrupted write may leave partial contents.
- ZFS pools and general GPT partition discovery are unsupported.

## Application limits

The ELF translator covers a subset of the berlyx-utils x86-64 ABI. Unknown system calls return ENOSYS. Full thread and futex semantics, coherent shared mappings, general desktop graphics protocols and arbitrary desktop apps such as Firefox remain unsupported. The namespaces and user page tables are experimental and unsuitable as a security boundary.
