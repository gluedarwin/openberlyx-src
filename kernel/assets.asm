section .rodata
global wall_z, wall_end, sdk_z, sdk_end, icons, mbr
align 16
wall_z: incbin "build/native/wall.deflate"
wall_end:
sdk_z: incbin "build/native/sdk.deflate"
sdk_end:
global gcc_z, gcc_end, gcc_prefix
gcc_prefix: incbin "build/native/gcc.deflate"
gcc_z: incbin "build/native/gcc.lz4"
gcc_end:
align 16
icons: incbin "build/native/icons.raw"
mbr: incbin "build/native/mbr.bin"
section .note.GNU-stack noalloc noexec nowrite progbits
section .rodata
global ca_roots
ca_roots: incbin "build/native/ca.bin"
align 16
global ui_elf,ui_end,bb_elf,bb_end,ld_elf,ld_end
ui_elf: incbin "build/obgui"
ui_end:
align 16
bb_elf: incbin "build/busybox/busybox"
bb_end:
align 16
ld_elf: incbin "build/ld-musl.so"
ld_end:
align 16
global obtools_elf, obtools_end
obtools_elf: incbin "build/obtools"
obtools_end:
align 16
global module_full, module_end
module_full: incbin "build/native/full.ko"
module_end:
align 16
global drive_elf, drive_end
drive_elf: incbin "build/drive"
drive_end:
align 16
global dosu_elf, dosu_end
dosu_elf: incbin "build/dosu"
dosu_end:
align 16
global bixie_vocab
bixie_vocab: incbin "vendor/bixie/vocab.bin"

align 16
global git_src, git_end, http_src, http_end
git_src: incbin "vendor/git/git"
git_end:
http_src: incbin "vendor/git/git-remote-http"
http_end:

align 16
global voice_elf, voice_end
voice_elf: incbin "vendor/voice/obvoice"
voice_end:
