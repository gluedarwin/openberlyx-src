#!/bin/sh
# QEMU uses one dedicated local image. No device passthrough or shared folders.
set -eu
if [ -n "${OB_MODEL:-}" ]; then
    OB_MODEL=$(realpath "$OB_MODEL")
    case "$OB_MODEL" in *,*) echo "Commas in model paths are unsupported" >&2; exit 1 ;; esac
    if [ ! -f "$OB_MODEL" ] || [ "$(wc -c < "$OB_MODEL")" -ne 381093344 ]; then
        echo "OB_MODEL requires the pinned Bixie 190M checkpoint" >&2; exit 1
    fi
fi
if [ -n "${OB_ELF:-}" ]; then OB_ELF=$(realpath "$OB_ELF"); fi
if [ -n "${OB_USB:-}" ]; then
    if [ -L "$OB_USB" ] || [ ! -f "$OB_USB" ]; then
        echo 'OB_USB requires a regular raw test image' >&2
        exit 1
    fi
    OB_USB=$(realpath "$OB_USB")
    case "$OB_USB" in *,*) echo 'Commas in USB image paths are unsupported' >&2; exit 1 ;; esac
fi
cd "$(dirname "$0")"
if [ -f OpenBerlyx.iso ]; then
    iso=OpenBerlyx.iso
else
    cd ../build
    iso=openberlyx-native.iso
fi
qemu=$(printenv QEMU || printf qemu-system-x86_64)
disk=OpenBerlyx.raw
net=user,model=rtl8139
live=no
efi=no
for arg in "$@"; do
    case "$arg" in
        --uefi) efi=yes ;;
        --live) live=yes ;;
        --offline) net=none ;;
        --install) disk=NewDisk.raw ;;
        *) echo "Usage: $0 [--offline] [--uefi] [--live | --install]" >&2; exit 2 ;;
    esac
done
mem=2048

set -- -name OpenBerlyx -machine pc -m "$mem" -smp 1 -cpu max -vga none -device VGA,edid=on,xres=1920,yres=1080,refresh_rate=60000 \
    -nic "$net" -serial none
if [ -n "${OB_MIRROR_HZ:-}" ]; then
    case "$OB_MIRROR_HZ" in 60|75|90|120|144) ;; *) echo 'Choose 60, 75, 90, 120 or 144 Hz' >&2; exit 2 ;; esac
    set -- "$@" -device "secondary-vga,id=second,xres=1920,yres=1080,refresh_rate=${OB_MIRROR_HZ}000"
fi
if [ -n "${OB_USB:-}" ] || [ "${OB_HID:-0}" = 1 ]; then
    set -- "$@" -device pci-ohci,id=ohci,num-ports=6
fi
if [ -n "${OB_USB:-}" ]; then
    for boot_image in OpenBerlyx.raw NewDisk.raw "$iso"; do
        if [ "$OB_USB" -ef "$boot_image" ]; then
            echo "Refusing to attach a boot image as USB storage" >&2
            exit 1
        fi
    done
    set -- "$@" -drive "file=$OB_USB,if=none,id=stick,format=raw" -device usb-storage,bus=ohci.0,drive=stick
fi
if [ -n "${OB_MODEL:-}" ]; then
    set -- "$@" -device "loader,file=$OB_MODEL,addr=0x40000000,force-raw=on"
fi
if [ -n "${OB_ELF:-}" ]; then set -- "$@" -fw_cfg "name=opt/ob/elf,file=$OB_ELF"; fi
if [ "${OB_HID:-0}" = 1 ]; then
    set -- "$@" -device usb-kbd,bus=ohci.0 -device usb-mouse,bus=ohci.0
else
    if "$qemu" -device help 2>/dev/null | grep -q 'virtio-multitouch-pci'; then
        set -- "$@" -device virtio-multitouch-pci
    fi
    # QEMU routes wheel events to the last registered pointing device.
    set -- "$@" -device virtio-tablet-pci
fi
if [ -n "${OB_AUDIO:-}" ]; then
    set -- "$@" -audiodev "$OB_AUDIO,id=speaker" -device AC97,audiodev=speaker
fi
if [ "$efi" = yes ]; then
    fw=${OVMF_DIR:-/usr/share/OVMF}
    if [ "$iso" = openberlyx-native.iso ]; then iso=openberlyx-uefi.iso; fi
    set -- "$@" -drive if=pflash,unit=0,format=raw,readonly=on,file="$fw/OVMF_CODE_4M.fd" \
        -drive if=pflash,unit=1,format=raw,snapshot=on,file="$fw/OVMF_VARS_4M.fd"
fi
if [ "$live" = yes ]; then
    exec "$qemu" "$@" -boot d -cdrom "$iso"
fi
if [ -L "$disk" ]; then
    echo "Refusing a symbolic link as the VM disk" >&2
    exit 1
fi
if [ ! -e "$disk" ]; then
    (set -C; umask 077; dd if=/dev/zero of="$disk" bs=1024 count=0 seek=524288 2>/dev/null)
fi
if [ ! -f "$disk" ] || [ "$(wc -c < "$disk")" -ne 536870912 ]; then
    echo "Expected a 512 MiB regular VM image" >&2
    exit 1
fi
set -- "$@" -drive file="$disk",if=none,id=ob,format=raw \
    -device ide-hd,drive=ob,bus=ide.0,unit=0,serial=OPENBERLYX-VM
if [ "$(dd if="$disk" bs=1 skip=432 count=8 2>/dev/null | LC_ALL=C tr -cd 'A-Z')" = OBNATIVE ]; then
    exec "$qemu" "$@" -boot c
fi
exec "$qemu" "$@" -boot order=cd,once=d -cdrom "$iso"
