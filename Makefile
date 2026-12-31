B := build/native
MAGICK := $(shell command -v magick || command -v convert)
CFLAGS := -std=gnu11 -ffreestanding -O2 -Wall -Wextra -nostdlib -fno-stack-protector -fno-pie -fno-builtin -mno-red-zone -mno-mmx -mno-sse -mno-sse2 -I. -I$(B) -MMD -MP
D := $(B)/deps
CFLAGS += -Inet -I$(D)/lwip-2.2.1/src/include -I$(D)/bearssl-0.6/inc
C := $(wildcard abi/*.c) $(wildcard net/*.c) kernel/kernel.c kernel/runtime.c drivers/keyboard.c drivers/input.c drivers/usb.c drivers/audio.c drivers/net.c filesystem/store.c shell/native.c $(wildcard desktop/*.c)
C += kernel/virtual.c kernel/arena.c
O := $(B)/multiboot.o $(B)/boot.o $(B)/assets.o $(B)/gate.o $(C:%.c=$(B)/%.o)
.PHONY: all iso run test clean kernel
all: iso
iso: build/openberlyx-native.iso
kernel: $(B)/multiboot.elf
build/openberlyx-native.iso: $(B)/kernel.bin $(B)/cd.bin tools/iso.py
	python3 tools/iso.py
$(B)/cd.bin: boot/cd.asm boot/ram.inc | $(B)
	nasm -f bin $< -o $@
$(B)/kernel.bin: $(B)/kernel.elf
	objcopy -O binary $< $@
$(B)/multiboot.elf: $(B)/kernel.elf
	objcopy -O elf32-i386 --set-start=0x101000 $< $@
$(B)/native.a: tools/vendor.py vendor/SHA256SUMS net/arch/cc.h net/lwipopts.h | $(B)
	python3 tools/vendor.py
$(B)/abi/socket.o $(B)/drivers/net.o $(patsubst %.c,$(B)/%.o,$(wildcard net/*.c)): $(B)/native.a
$(B)/kernel.elf: $(O) kernel/linker.ld $(B)/native.a
	ld -T kernel/linker.ld -nostdlib --gc-sections -u multiboot_start -o $@ $(O) $(B)/native.a $(LV_SRC:%=$(LV)/%.o)
$(B)/%.o: kernel/%.asm | $(B)
	nasm -f elf64 $< -o $@
build/obtop: tools/obtop.c tools/activity.h | $(B)
	$(MUSL_CC) -Os -Wall -Wextra -fPIE -pie -s $< -o $@
$(B)/quickjs/quickjs.h: vendor/sdk/quickjs.tar.xz | $(B)
	mkdir -p $(@D)
	tar -xf $< -C $(@D) --strip-components=1
	touch $@
$(B)/quickjs/lib.a: $(B)/quickjs/quickjs.h
	cd $(@D) && $(MUSL_CC) -Os -D_GNU_SOURCE -DCONFIG_VERSION='"2025-09-13"' -fwrapv -c quickjs.c dtoa.c libregexp.c libunicode.c cutils.c
	cd $(@D) && ar rcs lib.a quickjs.o dtoa.o libregexp.o libunicode.o cutils.o
build/obweb: $(B)/quickjs/lib.a gui/web.c gui/web.h gui/page.js gui/channel.h vendor/sdk/stb_image.h vendor/sdk/typed.min.js
	python3 -c 'print(",".join(map(str,open("vendor/sdk/typed.min.js","rb").read()))+",")' >$(B)/typed.inc
	python3 -c 'print(",".join(map(str,open("gui/page.js","rb").read()))+",")' >$(B)/page.inc
	$(MUSL_CC) -Os -I. -I$(B) -I$(B)/quickjs -static -no-pie -s gui/web.c $< -lm -o $@
$(B)/sdk.h: $(shell find gui/berlyxoffice -name "*.lua") build/obtop build/obweb
build/fix: fix/launcher.c | $(B)
	$(MUSL_CC) -Os -fPIE -pie -s $< -o $@
$(B)/sdk.h: $(shell find vendor/terminal -type f) $(wildcard vendor/ports/* vendor/mpv/* vendor/additional/*) $(B)/ca.bin fix/OpenBerlyx.mk $(B)/wall.raw tools/sdk.py $(wildcard vendor/sdk/*) $(shell find vendor/pkgsrc -type f) fix/native.py build/fix
	python3 tools/sdk.py
$(B)/gcc.h: tools/gcc.py vendor/gcc/SHA256SUMS $(wildcard vendor/gcc/*.apk) | $(B)
	python3 tools/gcc.py
$(B)/abi/gui.o: $(B)/sdk.h $(B)/native.a
$(B)/assets.o: vendor/git/git vendor/git/git-remote-http
$(B)/abi/loader.o: $(B)/sdk.h $(B)/gcc.h
$(B)/assets.o: $(B)/gcc.h
$(B)/assets.o: $(B)/sdk.h $(B)/mbr.bin $(B)/icons.raw
$(B)/mbr.bin: boot/disk.asm boot/ram.inc | $(B)
	nasm -f bin $< -o $@
$(B)/wall.raw: desktop/assets/wall.svg | $(B)
	rsvg-convert -w 1920 -h 1080 $< -o $(B)/wall.png
	$(MAGICK) $(B)/wall.png -depth 8 BGRA:$@
$(B)/icons.raw: tools/icons.py desktop/symbols.def $(wildcard desktop/assets/material/*.svg desktop/assets/apps/*.svg desktop/assets/*.png) | $(B)
	python3 $< $@
$(B)/font.h: tools/font.py $(wildcard desktop/assets/fonts/*.ttf) | $(B)
	python3 $< > $@
$(B)/desktop/draw.o: $(B)/font.h
$(B)/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
$(B):
	mkdir -p $@
run: iso
	tools/run.sh
test: iso
	$(CC) -Idrivers -Wall -Wextra -Werror tests/keyboard.c drivers/keyboard.c -o $(B)/keyboard-test
	$(B)/keyboard-test
	python3 tests/boot.py
clean:
	rm -f build/fix build/obtop build/obweb
	rm -f build/dosu
	rm -rf build/native build/drive-src build/drive build/codec.stamp build/zstd build/xz build/obtools build/commands.tsv build/busybox build/luajit build/gui.inc build/obgui build/ld-musl.so build/openberlyx-native.iso build/openberlyx-uefi.iso build/efi.img build/BOOTX64.EFI
-include $(O:.o=.d)
$(B)/assets.o: $(B)/ca.bin
$(B)/ca.bin: tools/roots.py | $(B)
	python3 $< $@
uefi: build/openberlyx-uefi.iso
build/efi.img: $(B)/multiboot.elf tools/efi.sh boot/grub.cfg
	sh tools/efi.sh
build/openberlyx-uefi.iso: build/efi.img $(B)/kernel.bin $(B)/cd.bin tools/iso.py
	python3 tools/iso.py --efi
.PHONY: test-uefi
test-uefi: uefi
	python3 tests/uefi.py

LV := $(B)/lvgl
LV_SRC := core/lv_disp core/lv_event core/lv_group core/lv_indev \
    core/lv_indev_scroll core/lv_obj core/lv_obj_class core/lv_obj_draw \
    core/lv_obj_pos core/lv_obj_scroll core/lv_obj_style core/lv_obj_style_gen \
    core/lv_obj_tree core/lv_refr core/lv_theme misc/lv_anim \
    misc/lv_anim_timeline misc/lv_area misc/lv_async misc/lv_bidi \
    misc/lv_color misc/lv_fs misc/lv_gc misc/lv_ll \
    misc/lv_log misc/lv_lru misc/lv_math misc/lv_mem \
    misc/lv_printf misc/lv_style misc/lv_timer misc/lv_tlsf \
    misc/lv_txt misc/lv_txt_ap misc/lv_utils draw/lv_draw \
    draw/lv_draw_arc draw/lv_draw_img draw/lv_draw_label draw/lv_draw_layer \
    draw/lv_draw_line draw/lv_draw_mask draw/lv_draw_rect draw/lv_draw_transform \
    draw/lv_draw_triangle draw/lv_img_buf draw/lv_img_cache draw/lv_img_decoder \
    draw/sw/lv_draw_sw draw/sw/lv_draw_sw_arc draw/sw/lv_draw_sw_blend draw/sw/lv_draw_sw_dither \
    draw/sw/lv_draw_sw_gradient draw/sw/lv_draw_sw_img draw/sw/lv_draw_sw_layer draw/sw/lv_draw_sw_letter \
    draw/sw/lv_draw_sw_line draw/sw/lv_draw_sw_polygon draw/sw/lv_draw_sw_rect draw/sw/lv_draw_sw_transform \
    hal/lv_hal_disp hal/lv_hal_indev hal/lv_hal_tick font/lv_font \
    font/lv_font_fmt_txt font/lv_font_montserrat_14 widgets/lv_bar widgets/lv_btn \
    widgets/lv_canvas widgets/lv_img widgets/lv_label widgets/lv_slider \
    widgets/lv_textarea widgets/lv_switch extra/lv_extra extra/layouts/flex/lv_flex extra/layouts/grid/lv_grid
LV_FLAGS := -msse2 -DLV_CONF_INCLUDE_SIMPLE -Idesktop -I$(LV) -ffunction-sections -fdata-sections
$(LV)/.unpacked: vendor/lvgl-8.3.11-src.tar.gz
	mkdir -p $(LV)
	tar xzf $< -C $(LV)
	touch $@
$(LV)/%.o: $(LV)/.unpacked desktop/lv_conf.h
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(LV_FLAGS) -c $(LV)/src/$*.c -o $@
$(B)/desktop/lv_port.o $(B)/desktop/draw.o: $(LV)/.unpacked
$(B)/desktop/lv_port.o $(B)/desktop/draw.o: CFLAGS += $(LV_FLAGS)
$(B)/kernel.elf: $(LV_SRC:%=$(LV)/%.o)

MUSL_CC ?= musl-gcc
MUSL_LD ?= /lib/ld-musl-x86_64.so.1
build/ld-musl.so: $(MUSL_LD)
	mkdir -p build
	cp -L $< $@
build/busybox/busybox: vendor/busybox.tar.bz2 abi/busybox.sh abi/commands.txt
	MUSL_CC="$(MUSL_CC)" sh abi/busybox.sh
build/luajit/src/libluajit.a: vendor/luajit.tar.xz
	mkdir -p build/luajit
	tar xf $< -C build/luajit --strip-components=1
	$(MAKE) -C build/luajit/src BUILDMODE=static CC="$(MUSL_CC)" HOST_CC=cc XCFLAGS="-DLUAJIT_DISABLE_FFI -DLUAJIT_NO_UNWIND" libluajit.a
build/obgui: gui/embed.py gui/host.c gui/ob.lua gui/store.lua gui/demo.lua gui/channel.h build/luajit/src/libluajit.a
	python3 gui/embed.py >build/gui.inc
	$(MUSL_CC) -Os -fPIE -pie -s -Ibuild -Ibuild/luajit/src gui/host.c build/luajit/src/libluajit.a -lm -o $@
$(B)/assets.o: build/obgui build/busybox/busybox build/ld-musl.so
$(B)/abi/loader.o: abi/loader.c build/busybox/busybox Makefile tools/commands.py tools/obtools/names.txt
	@mkdir -p $(@D)
	sed -n '/^const char applet_names\[/,/^;/ { /^"/p; }' build/busybox/include/applet_tables.h >$(B)/applets.inc
	python3 tools/commands.py >$(B)/obtools.inc
	$(CC) $(CFLAGS) -c abi/loader.c -o $@

.PHONY: test-abi
test-abi: iso
	MUSL_CC="$(MUSL_CC)" python3 tests/abi.py

build/codec.stamp: abi/codecs.sh vendor/xz.tar.xz vendor/zstd.tar.xz
	MUSL_CC="$(MUSL_CC)" sh abi/codecs.sh
	touch $@
build/obtools: $(wildcard tools/obtools/*.c tools/obtools/*.h) build/codec.stamp
	$(MUSL_CC) -Os -fPIE -pie -s -Ibuild/xz/src/liblzma/api -Ibuild/zstd/lib tools/obtools/*.c build/xz/src/liblzma/.libs/liblzma.a build/zstd/lib/libzstd.a -o $@
build/dosu: tools/dosu.c
	$(MUSL_CC) -Os -static -no-pie -s -Wall -Wextra $< -o $@
$(B)/assets.o: build/obtools build/dosu
$(B)/shell/native.o: shell/native.c $(B)/abi/loader.o
$(B)/abi/files.o: abi/files.c $(B)/abi/loader.o

$(B)/full.ko: kernel/modules/full.c | $(B)
	$(CC) $(CFLAGS) -fno-asynchronous-unwind-tables -fno-tree-loop-distribute-patterns -c $< -o $@
$(B)/assets.o: $(B)/full.ko

.PHONY: test-commands
test-commands: iso
	python3 tests/roles.py
	MUSL_CC="$(MUSL_CC)" python3 tests/commands.py
	python3 tests/utilities.py
	python3 tests/sessions.py

build/drive: tools/drive.c tools/xfs.c vendor/usb/lwext4.tar.gz vendor/usb/fatfs.tar.gz
	mkdir -p build/drive-src/fat build/drive-src/ext
	tar -xzf vendor/usb/fatfs.tar.gz -C build/drive-src/fat
	tar -xzf vendor/usb/lwext4.tar.gz --strip-components=1 -C build/drive-src/ext
	sed -i -E 's/(FF_CODE_PAGE\s+)932/\1437/;s/(FF_USE_LFN\s+)0/\12/;s/(FF_LFN_UNICODE\s+)0/\12/;s/(FF_FS_EXFAT\s+)0/\11/;s/(FF_FS_NORTC\s+)0/\11/' build/drive-src/fat/ffconf.h
	$(MUSL_CC) -Os -fPIE -pie -s -ffunction-sections -fdata-sections -Wl,--gc-sections -DCONFIG_USE_DEFAULT_CFG=1 -DCONFIG_DEBUG_PRINTF=0 -DCONFIG_DEBUG_ASSERT=0 -DCONFIG_HAVE_OWN_OFLAGS=0 -Ibuild/drive-src/fat -Ibuild/drive-src/ext/include tools/drive.c tools/xfs.c build/drive-src/fat/*.c build/drive-src/ext/src/*.c -o $@
$(B)/assets.o: build/drive
$(B)/prefix.inc: vendor/firefox/nsHtml5NamedCharactersInclude.inc tools/entity_prefix.py | $(B)
	python3 tools/entity_prefix.py >$@
$(B)/desktop/entities.o: $(B)/prefix.inc
$(B)/ports.inc: tools/ports.py $(wildcard gui/apps/*.lua) | $(B)
	python3 tools/ports.py >$@
$(B)/desktop/ports.o: $(B)/ports.inc
$(B)/transfer.inc: tools/transfer.py | $(B)
	python3 $< > $@
$(B)/desktop/display.o: $(B)/transfer.inc

.PHONY: test-compositor
test-compositor: iso $(B)/motion-test
	$(B)/motion-test
	python3 tests/compositor.py
$(B)/motion-test: tests/motion.c desktop/motion.c desktop/display.c desktop/motion.h desktop/compositor.h $(B)/transfer.inc
	$(CC) -I. -I$(B) -O2 -ffunction-sections -fdata-sections -Wl,--gc-sections -Wall -Wextra -Werror tests/motion.c desktop/motion.c desktop/display.c -o $@

$(B)/assets.o: vendor/bixie/vocab.bin
$(B)/desktop/llm.o: CFLAGS += -msse2
$(B)/desktop/llm.o $(B)/desktop/bixie.o: $(B)/native.a

$(B)/assets.o: vendor/voice/obvoice
$(B)/desktop/qwen.o: CFLAGS += -msse2 -ffp-contract=off
$(B)/desktop/voice.o $(B)/drivers/usb.o: $(B)/native.a

.PHONY: test-radio
test-radio: $(B)/native.a
	@set -e; for test in ncm station tether; do \
	$(CC) -I. -I$(D)/bearssl-0.6/inc -Wall -Wextra -Werror -no-pie -ffunction-sections -Wl,--gc-sections tests/$$test.c $(B)/native.a -o $(B)/test-$$test; \
	$(B)/test-$$test; done
