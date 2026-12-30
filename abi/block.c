#include "internal.h"
// RAM, loopback and removable media are exposed. The boot disk stays installer-only.
byte ramdisk[512][PAGE] __attribute__((aligned(PAGE)));
bool swap_active;
extern int swap_used;
static int loop;
static byte loop_info[232];
static U loop_start, loop_limit;
static bool readonly;
static struct {
    unsigned start, count;
} part[4], removable[4];
static bool stick(int device) {
    return device >= 0x800 && device <= 0x804;
}
int usb_scan(void) {
    extern int dev;
    byte mbr[512];
    if (usb_blocks(0, 1, mbr, false))
        return -5;
    memset(removable, 0, sizeof removable);
    if (mbr[510] != 85 || mbr[511] != 170)
        return 0;
    for (int i = 0; i < 4; i++) {
        const byte *entry = mbr + 446 + 16 * i;
        unsigned lba, n;
        memcpy(&lba, entry + 8, 4);
        memcpy(&n, entry + 12, 4);
        if ((entry[0] & 127) || !entry[4] || entry[4] == 0xee || entry[4] == 5 || entry[4] == 15 ||
            !lba || !n || lba >= usb_sectors() || n > usb_sectors() - lba)
            continue;
        if (new_ram(dev, fmt("sda%d", i + 1), 0060600, 0x801 + i) < 0)
            return -28;
        removable[i].start = lba;
        removable[i].count = n;
    }
    return 0;
}
static int partition(int i) {
    return i > 0 && i < 5 && part[i - 1].count;
}
static void scan(void) {
    memset(part, 0, sizeof part);
    byte *mbr = ramdisk[0];
    if (mbr[510] != 85 || mbr[511] != 170)
        return;
    for (int i = 0; i < 4; i++) {
        unsigned lba, n;
        memcpy(&lba, mbr + 454 + 16 * i, 4);
        memcpy(&n, mbr + 458 + 16 * i, 4);
        if (!n || !lba || lba >= 4096 || n > 4096 - lba)
            continue;
        part[i].start = lba;
        part[i].count = n;
        extern int dev;
        new_ram(dev, fmt("ram0p%d", i + 1), 0060644, 0x101 + i);
    }
}
U device_size(int n) {
    int dev = meta[n].rdev;
    if (dev == 0x800)
        return (U)usb_sectors() * 512;
    if (stick(dev))
        return (U)removable[dev - 0x801].count * 512;
    if (dev == 0x100)
        return sizeof ramdisk;
    if (partition(dev - 0x100))
        return (U)part[dev - 0x101].count * 512;
    if (dev == 0x700 && loop && nodes[loop].len > loop_start) {
        U len = nodes[loop].len - loop_start;
        return loop_limit ? MIN(len, loop_limit) : len;
    }
    return 0;
}
int device_io(File *f, U address, U n, bool write, U *pos) {
    int id = f->node, device = meta[id].rdev;
    if (device == 0xfe02) {
        static int16_t samples[4096];
        extern int sound_level;
        if (!write)
            return -9;
        n = MIN(n, sizeof samples);
        if (from_user(samples, address, n))
            return -14;
        static bool started;
        if(!started){started=true;logline("PCM device streaming");}
        return audio_write(samples, n, sound_level);
    }
    if (device == 0x107)
        return module_io(address, n, write);
    if (device == 0xfe01)
        return write ? -19 : -11;
    if ((meta[id].mode & 0170000) != 0060000)
        return -22;
    U size = device_size(id);
    if (!size)
        return -6;
    if (*pos >= size)
        return write ? -28 : 0;
    n = MIN(n, size - *pos);
    if (stick(device)) {
        unsigned start = device == 0x800 ? 0 : removable[device - 0x801].start;
        if (task->domain.uid)
            return -1;
        static byte temp[4096];
        unsigned skip = *pos % 512;
        n = MIN(n, sizeof(temp) - skip);
        int blocks = (n + skip + 511) / 512;
        if (!n)
            return 0;
        if ((!write || skip || n % 512) && usb_blocks(start + *pos / 512, blocks, temp, false))
            return -5;
        if (write) {
            if (from_user(temp + skip, address, n))
                return -14;
            if (usb_blocks(start + *pos / 512, blocks, temp, true))
                return -5;
        } else if (to_user(address, temp + skip, n))
            return -14;
        *pos += n;
        return n;
    }
    if (device != 0x700 && swap_active)
        return -16;
    byte *base = (byte *)ramdisk;
    if (device == 0x700) {
        if (write && (readonly || frozen || (meta[loop].flags & 48)))
            return -30;
        base = (byte *)files[loop] + loop_start;
    } else if (device > 0x100)
        base += 512 * part[device - 0x101].start;
    if (write) {
        static char tmp[SIZE];
        if (device == 0x700) {
            if (nodes[loop].len >= SIZE)
                return -27;
            memcpy(tmp, files[loop], nodes[loop].len);
            if (from_user(tmp + loop_start + *pos, address, n))
                return -14;
            if (!write_bytes(loop, tmp, nodes[loop].len))
                return -5;
        } else if (from_user(base + *pos, address, n))
            return -14;
    } else if (to_user(address, base + *pos, n))
        return -14;
    *pos += n;
    return n;
}
void block_report(char *buf, int cap, bool swap) {
    if (swap) {
        strcopy(buf, "Filename\tType\tSize\tUsed\tPriority\n", cap);
        if (swap_active)
            strcopy(buf + strlen(buf), fmt("/dev/ram0 partition 2044 %d -1\n", swap_used * 4),
                    cap - strlen(buf));
        return;
    }
    strcopy(buf, "major minor  #blocks  name\n\n   1  0  2048 ram0\n", cap);
    for (int i = 0; i < 4; i++)
        if (part[i].count)
            strcopy(buf + strlen(buf),
                    fmt("   1  %d  %d ram0p%d\n", i + 1, part[i].count / 2, i + 1),
                    cap - strlen(buf));
    if (usb_sectors())
        strcopy(buf + strlen(buf), fmt("   8  0  %d sda\n", usb_sectors() / 2), cap - strlen(buf));
    for (int i = 0; i < 4; i++)
        if (removable[i].count)
            strcopy(buf + strlen(buf),
                    fmt("   8  %d  %d sda%d\n", i + 1, removable[i].count / 2, i + 1),
                    cap - strlen(buf));
    if (loop)
        strcopy(buf + strlen(buf), fmt("   7  0  %d loop0\n", nodes[loop].len / 1024),
                cap - strlen(buf));
}
int swap_control(U ptr, bool on) {
    char s[PATH_MAX_OB];
    if (user_string(s, ptr, sizeof s))
        return -14;
    if (task->domain.uid)
        return -1;
    if (!eq(s, "/dev/ram0"))
        return -19;
    if (swap_active == on)
        return on ? -16 : -22;
    if (on && memcmp(&ramdisk[0][4086], "SWAPSPACE2", 10))
        return -22;
    if (!on && swap_used)
        return -16;
    swap_active = on;
    return 0;
}
bool loop_backing(int id) {
    return loop && id == loop;
}
int device_control(File *f, U cmd, U arg) {
    cmd = (unsigned)cmd;
    int n = f->node;
    struct metadata *m = meta + n;
    if (cmd == 0x80086601 || cmd == 0x80046601)
        return to_user(arg, &m->flags, 4);
    if (cmd == 0x40086602 || cmd == 0x40046602) {
        if (task->domain.uid && task->domain.uid != m->uid)
            return -1;
        unsigned v;
        if (from_user(&v, arg, 4))
            return -14;
        if (v & ~0x30)
            return -95;
        m->flags = v;
        return ramfile[n] || save_settings() ? 0 : -5;
    }
    if (cmd == 0xc0045877 || cmd == 0xc0045878) {
        if (task->domain.uid || n != ROOT)
            return -1;
        if (frozen == (cmd == 0xc0045877))
            return -16;
        if (!volume_sync())
            return -5;
        frozen = !frozen;
        return 0;
    }
    if (cmd == 0xc0185879) {
        if (n != ROOT || task->domain.uid)
            return -1;
        U range[3];
        if (from_user(range, arg, sizeof range))
            return -14;
        U end = range[0] + range[1], total = 0;
        if (end < range[0])
            end = ~0ULL;
        if (range[2] <= SIZE)
            for (int j = FIRST; j < SLOTS; j++) {
                U offset = (U)(j - FIRST) * SIZE;
                if (!nodes[j].kind && offset >= range[0] && offset + SIZE <= end) {
                    reset_file_slot(j);
                    total += SIZE;
                }
            }
        range[1] = total;
        return to_user(arg, range, sizeof range);
    }
    if (m->rdev == 0xfe00 && cmd == 0x80247009) {
        struct date t = now();
        int a[9] = {t.second, t.minute, t.hour, t.day, t.month - 1, t.year - 1900, 0, 0, 0};
        return to_user(arg, a, sizeof a);
    }
    if ((m->mode & 0170000) != 0060000)
        return -25;
    U size = device_size(n), sectors = size / 512;
    int block = 512;
    if (cmd == 0x301) {
        // HDIO_GETGEO. BusyBox derives its cylinder count from the sector count.
        if (!sectors)
            return -6;
        struct {
            byte heads, tracks;
            uint16_t cylinders;
            unsigned reserved;
            U start;
        } geometry = {1, 1, sectors, 0, 0};
        if (sectors >= 128) {
            geometry.heads = 4;
            geometry.tracks = 32;
            geometry.cylinders = sectors / 128;
        }
        if (stick(m->rdev) && m->rdev != 0x800)
            geometry.start = removable[m->rdev - 0x801].start;
        if (partition(m->rdev - 0x100))
            geometry.start = part[m->rdev - 0x101].start;
        return to_user(arg, &geometry, sizeof geometry);
    }
    if (cmd == 0x80081272)
        return to_user(arg, &size, 8);
    if (cmd == 0x1260)
        return to_user(arg, &sectors, 8);
    if (cmd == 0x1268 || cmd == 0x127b)
        return to_user(arg, &block, 4);
    if (cmd == 0x125f && m->rdev == 0x800)
        return task->domain.uid ? -1 : usb_scan();
    if (cmd == 0x125f && m->rdev == 0x100) {
        if (task->domain.uid || swap_active)
            return -1;
        scan();
        return 0;
    }
    if (m->rdev != 0x700)
        return -25;
    if (cmd == 0x4c05)
        return loop ? to_user(arg, loop_info, sizeof loop_info) : -6;
    if (task->domain.uid)
        return -1;
    if (cmd == 0x4c0a) {
        unsigned fd;
        if (from_user(&fd, arg, 4))
            return -14;
        int rc = device_control(f, 0x4c00, fd);
        if (rc)
            return rc;
        rc = device_control(f, 0x4c04, arg + 8);
        if (rc)
            loop = 0;
        return rc;
    }
    if (cmd == 0x4c00) {
        if (loop)
            return -16;
        if (arg >= FD_COUNT || !task->fd[arg])
            return -9;
        int id = task->fd[arg]->node;
        if (id < FIRST || nodes[id].kind != TEXT || (meta[id].mode & 0170000) != 0100000 ||
            ramfile[id])
            return -22;
        loop = id;
        loop_start = loop_limit = 0;
        readonly = !(task->fd[arg]->flags & 3);
        memset(loop_info, 0, sizeof loop_info);
        return 0;
    }
    if (!loop)
        return -6;
    if (cmd == 0x4c01) {
        loop = 0;
        return 0;
    }
    if (cmd == 0x4c04) {
        if (from_user(loop_info, arg, sizeof loop_info))
            return -14;
        memcpy(&loop_start, loop_info + 24, 8);
        memcpy(&loop_limit, loop_info + 32, 8);
        readonly |= loop_info[52] & 1;
        return 0;
    }
    if (cmd == 0x4c07)
        return 0;
    return -25;
}
