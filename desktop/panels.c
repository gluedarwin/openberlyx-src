#include "desktop/apps.h"
#include "desktop/compositor.h"

#include "drivers/wlan.h"
#include <string.h>
enum { SCAN_WIFI = 390, RADIO_PREV, RADIO_NEXT, RADIO_BACK, RADIO_JOIN, RADIO_ROW = 400 };
static int chosen = -1, first, passpos;
static char pass[64];
void radio_cancel(void) {
    memset(pass, 0, sizeof pass);
    chosen = -1;
    passpos = 0;
}
static void join(void) {
    if (chosen >= 0)
        wlan_join(chosen, pass);
    radio_cancel();
}
bool radio_key(int act, const char *text) {
    if (chosen < 0 || !wlan_present())
        return false;
    if (act == ESC)
        radio_cancel();
    else if (act == ENTER)
        join();
    else
        text_input(pass, &passpos, sizeof pass, act, text);
    return true;
}
static void radio_draw(int x, int y, int w) {
    if (!wlan_present()) {
        radio_cancel();
        return;
    }
    if (chosen >= 0) {
        label(x, y + 12, BOLD, ink, wlan_name(chosen));
        label(x, y + 67, NORMAL, muted, "WPA2 Personal   /   Password");
        char mask[65];
        int n = MIN((int)strlen(pass), 32);
        memset(mask, '*', n);
        mask[n] = '|';
        mask[n + 1] = 0;
        roundbox(x, y + 90, w, 64, 16, 0x25364e);
        cut(x + 16, y + 130, w - 32, BODY, WHITE, mask);
        button(x, y + 196, 164, "Cancel", RADIO_BACK, false);
        button(x + 180, y + 196, 164, "Join", RADIO_JOIN, true);
        return;
    }
    int count = wlan_count();
    first = CLAMP(first, 0, MAX(0, count - 4));
    cut(x, y + 12, w - 168, BOLD, ink, wlan_status());
    button(x + w - 145, y - 18, 145, "Scan", SCAN_WIFI, true);
    for (int j = 0; j < 4 && first + j < count; j++) {
        int i = first + j, top = y + 48 + j * 54;
        roundbox(x, top, w, 49, 15, over(x, top, w, 49) ? 0x354968 : 0x28384e);
        cut(x + 18, top + 32, w - 256, NORMAL, WHITE, wlan_name(i));
        label(x + w - 226, top + 32, NORMAL, 0xc7ddf2,
              wlan_security(i) == 1 ? "WPA2"
              : wlan_security(i)    ? "Unsupported"
                                    : "Open");
        label(x + w - 98, top + 32, NORMAL, 0xc7ddf2, fmt("%d dBm", wlan_signal(i)));
        hit(x, top, w, 49, RADIO_ROW + i);
    }
    if (count > 4) {
        button(x, y + 272, 106, "Prev", RADIO_PREV, false);
        button(x + 116, y + 272, 106, "Next", RADIO_NEXT, false);
    }
    if (connected)
        label(x + w - 196, y + 307, NORMAL, GREEN, address);
}
static int tab;
static bool confirm, busy, first_boot;
static int install_tab;
enum { INSTALL_DISK = 360, INSTALL_CLOCK, INSTALL_APPS, INSTALL_LOCAL, INSTALL_SRC = 370 };
static void clock_settings(int x, int y, int w) {
    struct date d = now();
    const char *labels[] = {tr("Year", "سال"), tr("Month", "ماه"), tr("Day", "روز"),
                            tr("Hour", "ساعت"), tr("Minute", "دقیقه")};
    int values[] = {d.year, d.month, d.day, d.hour, d.minute};
    for (int i = 0; i < 5; i++) {
        int cx = x + 65 + i * (w - 20) / 5;
        center(cx, y, BOLD, muted, labels[i]);
        button(cx - 40, y + 26, 80, "+", TIME + i * 2 + 1, false);
        center(cx, y + 108, TITLE, ink, fmt("%02d", values[i]));
        button(cx - 40, y + 132, 80, "-", TIME + i * 2, false);
    }
    button(x, y + 223, 190,
           prefs.clock12 ? tr("12-hour clock", "۱۲ ساعته") : tr("24-hour clock", "۲۴ ساعته"),
           CLOCK12, true);
    label(x + 228, y + 250, BODY, ink, time_str(true));
}
static void settings(int x, int y, int w, int h) {
    const char *sections[] = {
        tr("Appearance", "ظاهر"),          tr("Language", "زبان"),
        tr("Date & time", "تاریخ و زمان"), tr("Keyboard", "صفحه کلید"),
        tr("Displays", "نمایشگر"),         tr("Accessibility", "دسترس‌پذیری")};
    box(x, y, 238, h, side);
    box(x + 237, y, 1, h, stroke);
    icon(SETTINGS, x + 22, y + 24, 48);
    label(x + 84, y + 55, BOLD, ink, tr("Settings", "تنظیمات"));
    for (int i = 0; i < LEN(sections); i++) {
        int row = y + 100 + 56 * i;
        ui_select(x + 14, row, 210, 46, SET_TAB + i, tab == i);
        label(x + 34, row + 29, tab == i ? BOLD : NORMAL, tab == i ? WHITE : ink, sections[i]);
    }
    x += 282;
    w -= 326;
    label(x, y + 58, TITLE, ink, sections[tab]);
    box(x, y + 82, w, 1, stroke);
    y += 128;
    if (!tab) {
        ui_card(x - 18, y - 35, w + 36, 120, bg);
        ui_card(x - 18, y + 105, w + 36, 156, bg);
        ui_toggle(x + 375, y + 18, MIN(330, w - 386), tr("Menu bar", "نوار منو"), MENU_TOGGLE,
                  !!(desktop_flags & 2));
        label(x, y, BOLD, muted, tr("Window style", "رنگ پنجره"));
        button(x, y + 23, 166, tr("Light", "روشن"), THEME, !prefs.dark);
        button(x + 180, y + 23, 166, tr("Dark", "تیره"), THEME + 1, prefs.dark);
        label(x, y + 139, BOLD, muted, tr("Accent color", "رنگ اصلی"));
        Color colors[] = {0x2665dc, 0x7450cd, 0x008477, 0xbf436b};
        for (int i = 0; i < 4; i++) {
            int a = x + i * 84;
            if (prefs.accent == i)
                roundbox(a, y + 164, 66, 66, 33, ink);
            roundbox(a + 3, y + 167, 60, 60, 30, bg);
            roundbox(a + 7, y + 171, 52, 52, 26, colors[i]);
            hit(a, y + 164, 66, 66, ACCENT + i);
        }
    } else if (tab == 1) {
        label(x, y, BOLD, muted, tr("Desktop language", "زبان میز کار"));
        button(x, y + 35, 180, "English", LANGUAGE, !prefs.farsi);
        button(x + 196, y + 35, 180, "فارسی", LANGUAGE + 1, prefs.farsi);
    } else if (tab == 2) {
        clock_settings(x, y, w);
    } else if (tab == 3) {
        label(x, y, BOLD, muted, tr("Input sources", "زبان‌های ورودی"));
        const char *sources[] = {"EN  +  FA", "English", "فارسی"};
        for (int i = 0; i < 3; i++)
            button(x + i * 180, y + 26, 164, sources[i], SOURCES + i, prefs.sources == i);
        label(x, y + 137, BOLD, muted, tr("Active keyboard", "صفحه کلید فعال"));
        button(x, y + 165, 164, "English", LAYOUT, !keyboard_is_persian());
        button(x + 180, y + 165, 164, "فارسی", LAYOUT + 1, keyboard_is_persian());
        label(x, y + 269, BODY, ink, "Alt + Shift     /     Shift + Alt");
    } else if (tab == 5) {
        ui_toggle(x, y - 22, w, tr("Reduce motion", "کاهش حرکت"), ACCESS_MOTION,
                  desktop_flags & REDUCE_MOTION);
        ui_toggle(x, y + 42, w, tr("Reduce transparency", "کاهش شفافیت"), ACCESS_ALPHA,
                  desktop_flags & OPAQUE);
        ui_toggle(x, y + 106, w, tr("Increase contrast", "افزایش کنتراست"), ACCESS_CONTRAST,
                  desktop_flags & CONTRAST);
    } else {
        label(x, y, BOLD, muted, tr("Resolution  •  Landscape", "وضوح صفحه"));
        for (int i = 0; i < 4; i++)
            button(x + (i % 2) * 276, y + 35 + (i / 2) * 68, 256,
                   fmt("%d  ×  %d", resolutions[i][0], resolutions[i][1]), RES + i,
                   prefs.mode == i);
    }
    label(x, y + h - 163, NORMAL, muted,
          mounted ? tr("Saved on this disk", "ذخیره روی دیسک")
                  : tr("Live session • Changes last until restart", "تغییرات تا راه اندازی مجدد"));
}
static void info(int x, int y, int w, const char *labeltext, const char *value) {
    label(x, y, BOLD, muted, labeltext);
    cut(x + 235, y, w - 235, BODY, ink, value);
    box(x, y + 17, w, 1, stroke);
}
extern char kernel_end[];
void panel_draw(int x, int y, int w, int h) {
    if (app == MONITOR) {
        extern void activity_draw(int, int, int, int);
        activity_draw(x, y, w, h);
        return;
    }
    if (app == SETTINGS) {
        settings(x, y, w, h);
        return;
    }
    if (app == PORT) {
        port_draw(x, y, w, h);
        return;
    }
    int l = x + 66;
    w -= 132;
    icon(app == POWER ? 0 : app, l, y + 32, 72);
    label(l + 98, y + 61, TITLE, ink, app == FETCH ? "OpenBerlyx" : app_name(app));
    const char *desc = app == NETWORK     ? net_state
                       : app == MONITOR   ? tr("Live kernel counters", "وضعیت سیستم")
                       : app == INSTALLER ? disk_status
                                          : "OpenBerlyx   /   x86_64";
    label(l + 99, y + 94, BODY, app == NETWORK && connected ? GREEN : muted, desc);
    if (app == INSTALLER) {
        const char *choices[] = {"Disk", "Date & time", "Packages"};
        for (int i = 0; i < 3; i++)
            button(l + w - 442 + 150 * i, y + 43, 141, choices[i], INSTALL_DISK + i,
                   install_tab == i);
        if (install_tab == 1) {
            clock_settings(l, y + 158, w);
            return;
        }
        if (install_tab == 2) {
            label(l, y + 147, BOLD, ink,
                  "Install now to include these apps on the destination disk.");
            for (int i = 0; i < 3; i++) {
                int b = y + 166 + 54 * i;
                ui_toggle(l, b, w, catalog[i + 4].title, INSTALL_LOCAL + i, installed(i + 4) >= 0);
            }
            label(l, y + 357, BOLD, muted,
                  "Build from NetBSD pkgsrc in Terminal, then press F9 to return");
            button(l, y + 376, 212, "Build FIGlet", INSTALL_SRC, false);
            button(l + 226, y + 376, 212, "Build Par", INSTALL_SRC + 1, false);
            return;
        }
    }
    int row = y + 158;
    if (app != POWER)
        ui_card(l - 20, row - 42, w + 40, app == NETWORK ? 342 : app == INSTALLER ? 192 : 340, bg);
    if (app == FETCH) {
        info(l, row, w, tr("Kernel", "هسته"),
             fmt("OpenBerlyx   •   64-bit   •   Virtualization   %s", virtualization()));
        info(l, row + 56, w, tr("Display", "نمایشگر"),
             fmt("%d × %d   /   32 bpp", desktop_width(), desktop_height()));
        info(l, row + 112, w, tr("Memory", "حافظه"), fmt("%d MiB", ram_mb));
        info(l, row + 168, w, tr("Storage", "فضای ذخیره"), disk_status);
        info(l, row + 224, w, tr("Uptime", "زمان کار"),
             fmt("%d min   %d sec", (int)(ticks / 60000), (int)(ticks / 1000 % 60)));
        info(l, row + 280, w, tr("Input", "ورودی"),
             fmt("PS/2   •   %d VirtIO pointer devices", touch_devices));
    } else if (app == NETWORK) {

        button(l + w - 405, y + 44, 190,
               connected ? tr("Renew lease", "تمدید") : tr("Connect", "اتصال"), RECONNECT, true);
        button(l + w - 195, y + 44, 190, tr("Disconnect", "قطع اتصال"), DISCONNECT, false);
        if (wlan_present()) {
            radio_draw(l, row, w);
            return;
        }
        info(l, row, w, tr("Service", "سرویس"),
             fmt("%s    /    DHCP    /    %s", usb_network(NULL) ? usb_network(NULL) : "Ethernet",
                 network_service()));
        info(l, row + 56, w, "IPv4", *address ? address : "-");
        info(l, row + 112, w, tr("Gateway", "دروازه"),
             connected && eq(router, "0.0.0.0") ? tr("Not supplied", "اعلام نشده")
             : *router                          ? router
                                                : "-");
        info(l, row + 168, w, "DNS",
             connected && eq(dns, "0.0.0.0") ? tr("Not supplied", "اعلام نشده")
             : *dns                          ? dns
                                             : "-");
        info(l, row + 224, w, tr("Subnet mask", "ماسک شبکه"), network_mask());
        info(l, row + 280, w, usb_network(NULL) ? "USB   /   MAC" : "RTL8139   /   MAC",
             network_mac());
        label(l, row + 344, NORMAL, muted, fmt("Packets    /    RX  %d      TX  %d", rx, tx));
    } else if (app == INSTALLER) {
        info(l, row, w, tr("Destination", "مقصد"), "OPENBERLYX-VM   /   QEMU IDE 0");
        info(l, row + 56, w, tr("System", "سیستم"),
             "OpenBerlyx kernel + desktop + current live files");
        info(l, row + 112, w, tr("Capacity", "ظرفیت"),
             fmt("%d free slots   •   %d MiB file pool   •   %d MiB temporary", available(), FILE_POOL >> 20, temp_pool >> 20));
        if (busy) {
            label(l, row + 205, BOLD, accent, "Checking disk and installing…");
            return;
        }
        if (mounted) {
            button(l, row + 203, 225, tr("Restart", "راه اندازی مجدد"), RESTART, true);
            return;
        }
        if (!can_install) {
            label(l, row + 201, BODY, muted, "Use a new blank disk with the included launcher.");
            return;
        }
        ui_toggle(l + 415, row + 208, 310, "First boot setup", 39, first_boot);
        if (confirm) {
            label(l, row + 177, BOLD, ink,
                  tr("Write the boot sector and volume to this empty virtual disk?",
                     "نصب روی دیسک خالی؟"));
            button(l, row + 212, 205, tr("Install now", "نصب"), CONFIRM, true);
            button(l + 225, row + 212, 159, tr("Cancel", "لغو"), CANCEL, false);
        } else
            button(l, row + 202, 236, tr("Install OpenBerlyx", "نصب سیستم"), INSTALL, true);
        static int previous_stage;
        int stage = confirm ? 2 : 1;
        if (stage != previous_stage)
            logline(confirm ? "Installer confirm ready" : "Installer ready");
        previous_stage = stage;
    } else if (app == POWER) {
        label(l, row + 20, BODY, ink,
              mounted ? "Save open documents before shutting down."
                      : "Live files and preferences will be lost on shutdown.");
        button(l, row + 80, 176, tr("Restart", "راه اندازی مجدد"), RESTART, false);
        button(l + 202, row + 80, 176, tr("Power off", "خاموش کردن"), OFF, true);
    }
}
void panel_action(int action) {
    if (app == NETWORK && wlan_present()) {
        if (action == SCAN_WIFI || action == RECONNECT) {
            prefs.offline = false;
            radio_cancel();
            first = 0;
            wlan_scan();
            return;
        }
        if (action == RADIO_PREV) {
            first = MAX(0, first - 4);
            return;
        }
        if (action == RADIO_NEXT) {
            first += 4;
            return;
        }
        if (action == RADIO_BACK) {
            radio_cancel();
            return;
        }
        if (action == RADIO_JOIN) {
            join();
            return;
        }
        if (action >= RADIO_ROW && action < RADIO_ROW + wlan_count()) {
            radio_cancel();
            chosen = action - RADIO_ROW;
            if (wlan_security(chosen) != 1)
                join();
            return;
        }
        if (action == DISCONNECT)
            radio_cancel();
    }
    if (app == INSTALLER && action >= INSTALL_DISK && action <= INSTALL_SRC + 1) {
        confirm = false;
        if (action <= INSTALL_APPS)
            install_tab = action - INSTALL_DISK;
        else if (action >= INSTALL_SRC)
            source_action(8 + action - INSTALL_SRC);
        else if (action < INSTALL_LOCAL + 3) {
            int i = 4 + action - INSTALL_LOCAL;
            if (!package(i, installed(i) >= 0))
                notice(fs_error);
        }
        return;
    }
    if (app == MONITOR && action >= 330 && action <= 355) {
        extern void activity_action(int);
        activity_action(action);
        return;
    }
    if (action == RESTART || action == OFF) {
        shutdown(action == RESTART);
        return;
    }
    if (action == 39) {
        first_boot = !first_boot;
        return;
    }
    if (action == INSTALL || action == CANCEL) {
        confirm = action == INSTALL;
        return;
    }
    if (action == CONFIRM && confirm) {
        busy = true;
        redraw();
        uint32_t original_flags = desktop_flags;
        if (first_boot)
            desktop_flags &= ~1u;
        if (!install_system())
            desktop_flags = original_flags;
        busy = confirm = false;
        dirty = true;
        return;
    }
    if (action == DISCONNECT || action == RECONNECT) {
        prefs.offline = action == DISCONNECT;
        connect_network();
    } else if (action >= SET_TAB && action < SET_TAB + 6) {
        tab = action - SET_TAB;
        return;
    } else if (action == THEME || action == THEME + 1)
        prefs.dark = action - THEME;
    else if (action >= ACCENT && action < ACCENT + 4)
        prefs.accent = action - ACCENT;
    else if (action == LANGUAGE || action == LANGUAGE + 1)
        prefs.farsi = action - LANGUAGE;
    else if (action >= SOURCES && action < SOURCES + 3) {
        prefs.sources = action - SOURCES;
        layout(prefs.sources == 2);
        return;
    } else if (action == LAYOUT || action == LAYOUT + 1) {
        layout(action - LAYOUT);
        return;
    } else if (action >= RES && action < RES + 4) {
        mode(action - RES);
        open_app(SETTINGS);
    } else if (action >= ACCESS_MOTION && action <= ACCESS_CONTRAST)
        desktop_flags ^= REDUCE_MOTION << (action - ACCESS_MOTION);
    else if (action == CLOCK12)
        prefs.clock12 ^= 1;
    else if (action >= TIME && action < TIME + 10)
        change_time((action - TIME) / 2, action % 2 ? 1 : -1);
    else if (action >= PORT_FIELD && action < PORT_FIELD + 2) {
        port_focus(action - PORT_FIELD);
        return;
    } else
        return;
    if (!save_settings())
        notice(fs_error);
}
