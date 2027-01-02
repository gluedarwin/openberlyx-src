#!/bin/sh
# QEMU uses one dedicated local image. No device passthrough or shared folders.
set -eu
if [ -n "${OB_OFFICE:-}" ]; then
    OB_OFFICE=$(realpath "$OB_OFFICE")
    case "$OB_OFFICE" in *,*) echo "Commas in Office paths are unsupported" >&2; exit 1 ;; esac
    if [ -z "${OB_RUST:-}" ] || [ ! -f "$OB_OFFICE" ] || [ "$(sha256sum < "$OB_OFFICE" | cut -d' ' -f1)" != 897be1ccea34038ccd29cd23dfd8ddbee23fa3ef29812c5b1e60f77a22bee1bf ]; then
        echo "Use the matching OfficeSource.ob and Rust.ob developer files." >&2
        exit 1
    fi
fi
if [ -n "${OB_RUST:-}" ]; then
    OB_RUST=$(realpath "$OB_RUST")
    case "$OB_RUST" in *,*) echo "Commas in SDK paths are unsupported" >&2; exit 1 ;; esac
    if [ ! -f "$OB_RUST" ] || [ "$(sha256sum < "$OB_RUST" | cut -d' ' -f1)" != 3ccf53685f7001a5b715908848198d0d0b97bf63067f696bf67033c5bd3906de ]; then
        echo "Rust.ob failed verification. Rebuild it with tools/rust_sdk.py." >&2
        exit 1
    fi
    mem=${OB_RAM_MB:-4096}
else
    mem=${OB_RAM_MB:-2048}
fi
case "$mem" in ''|*[!0-9]*) echo "OB_RAM_MB must be an integer" >&2; exit 1 ;; esac
if [ "$mem" -lt 1024 ] || [ "$mem" -gt 65536 ]; then
    echo "Choose between 1024 and 65536 MiB for OB_RAM_MB" >&2; exit 1
fi
# Optional offline data only. The kernel verifies all weights before use.
if [ -n "${OB_MODEL:-}" ]; then
    OB_MODEL=$(realpath "$OB_MODEL")
    case "$OB_MODEL" in *,*) echo "Commas in paths are unsupported" >&2; exit 1 ;; esac
    test -f "$OB_MODEL"
    load=0x100000000
    case "$(wc -c < "$OB_MODEL" | tr -d ' ')" in
        381093344) model=0; need=1536; load=0x40000000 ;;
        352972352) model=1; need=1536; load=0x40000000 ;;
        937535744) model=2; need=3072; load=0x60000000 ;;
        1828486304) model=3; need=6144 ;;
        4444121792) model=4; need=8192 ;;
        8544268416) model=5; need=12288 ;;
        18711010176) model=6; need=22528 ;;
        *) echo "Unknown Bixie checkpoint size" >&2; exit 1 ;;
    esac
    if [ "$mem" -lt "$need" ]; then
        echo "Set OB_RAM_MB to at least $need for this checkpoint" >&2; exit 1
    fi
fi
if [ -n "${OB_VOICE:-}" ]; then
    OB_VOICE=$(realpath "$OB_VOICE")
    case "$OB_VOICE" in *,*) echo "Commas in paths are unsupported" >&2; exit 1 ;; esac
    if [ "$mem" -lt 1536 ] || [ ! -f "$OB_VOICE" ] || [ "$(wc -c < "$OB_VOICE")" -ne 29183301 ]; then
        echo "OB_VOICE requires the pinned English pack and 1536 MiB or more" >&2; exit 1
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
    set -- "$@" -device "loader,file=$OB_MODEL,addr=$load,force-raw=on" -fw_cfg "name=opt/ob/model,string=$model"
fi
if [ -n "${OB_VOICE:-}" ]; then
    set -- "$@" -device "loader,file=$OB_VOICE,addr=0x59000000,force-raw=on"
fi
if [ -n "${OB_RUST:-}" ]; then
    if [ "$mem" -lt 4096 ] || [ "${model:-}" = 2 ]; then
        echo "The Rust SDK needs at least 4096 MiB and shares memory with Bixie 1.5B." >&2
        exit 1
    fi
    if [ -n "${OB_OFFICE:-}" ]; then
        set -- "$@" -device "loader,file=$OB_OFFICE,addr=0x83000000,force-raw=on" -fw_cfg name=opt/ob/office,string=1
    fi
    set -- "$@" -device "loader,file=$OB_RUST,addr=0x60000000,force-raw=on" -fw_cfg name=opt/ob/rust,string=1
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
    mb=${OB_DISK_MB:-512}
    case "$mb" in ''|*[!0-9]*|0*) echo "Invalid OB_DISK_MB" >&2; exit 1 ;; esac
    if [ "$mb" -lt 512 ] || [ "$mb" -gt 4476 ] || [ $((mb % 4)) -ne 0 ]; then
        echo "Choose a multiple of 4 MiB from 512 to 4476 that fits guest RAM" >&2
        exit 1
    fi
    (set -C; umask 077; dd if=/dev/zero of="$disk" bs=1048576 count=0 seek="$mb" 2>/dev/null)
fi
test -f "$disk" || exit 1
bytes=$(wc -c < "$disk")
if [ "$bytes" -lt 536870912 ] || [ "$bytes" -gt 4693426176 ] || [ $((bytes % 4194304)) -ne 0 ]; then
    echo "Invalid OB disk size" >&2
    exit 1
fi
set -- "$@" -drive file="$disk",if=none,id=ob,format=raw \
    -device ide-hd,drive=ob,bus=ide.0,unit=0,serial=OPENBERLYX-VM
if [ "$(dd if="$disk" bs=1 skip=432 count=8 2>/dev/null | LC_ALL=C tr -cd 'A-Z')" = OBNATIVE ]; then
    exec "$qemu" "$@" -boot c
fi
exec "$qemu" "$@" -boot order=cd,once=d -cdrom "$iso"
