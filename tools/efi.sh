#!/bin/sh
set -eu
grub-mkstandalone -O x86_64-efi -d "${GRUB_DIR:-/usr/lib/grub/x86_64-efi}" --locales='' --fonts='' --install-modules='normal multiboot memdisk tar efi_gop gfxterm video video_fb' -o build/BOOTX64.EFI "boot/grub/grub.cfg=boot/grub.cfg" "boot/native.elf=build/native/multiboot.elf"
truncate -s 160M build/efi.img
mformat -i build/efi.img ::
mmd -i build/efi.img ::/EFI ::/EFI/BOOT
mcopy -i build/efi.img build/BOOTX64.EFI ::/EFI/BOOT/BOOTX64.EFI
