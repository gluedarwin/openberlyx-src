// Access removable media in a separate user process. No filesystem parser
// runs in supervisor mode. This tool never formats a device.
#include <errno.h>
#include <ext4.h>
#include <fcntl.h>
#include <ff.h>

#include <diskio.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int fd;
static uint64_t base, sectors;
static int blocks(void *p, uint64_t lba, uint32_t count, int out) {
    if (lba >= sectors || count > sectors - lba ||
        lseek(fd, (off_t)(base + lba) * 512, SEEK_SET) < 0)
        return EIO;
    size_t n = (size_t)count * 512;
    while (n) {
        ssize_t r = out ? write(fd, p, n) : read(fd, p, n);
        if (r <= 0)
            return EIO;
        p = (char *)p + r;
        n -= r;
    }
    return 0;
}
DSTATUS disk_initialize(BYTE d) {
    return d ? STA_NOINIT : 0;
}
DSTATUS disk_status(BYTE d) {
    return disk_initialize(d);
}
DRESULT disk_read(BYTE d, BYTE *p, LBA_t l, UINT n) {
    return d || blocks(p, l, n, 0) ? RES_ERROR : RES_OK;
}
DRESULT disk_write(BYTE d, const BYTE *p, LBA_t l, UINT n) {
    return d || blocks((void *)p, l, n, 1) ? RES_ERROR : RES_OK;
}
DRESULT disk_ioctl(BYTE d, BYTE op, void *arg) {
    if (d)
        return RES_PARERR;
    switch (op) {
    case CTRL_SYNC:
        return fsync(fd) ? RES_ERROR : RES_OK;
    case GET_SECTOR_SIZE:
        *(WORD *)arg = 512;
        break;
    case GET_SECTOR_COUNT:
        *(LBA_t *)arg = sectors;
        break;
    case GET_BLOCK_SIZE:
        *(DWORD *)arg = 1;
        break;
    default:
        return RES_PARERR;
    }
    return RES_OK;
}
static int ready(struct ext4_blockdev *dev) {
    (void)dev;
    return 0;
}
static int bread(struct ext4_blockdev *dev, void *p, uint64_t l, uint32_t n) {
    (void)dev;
    return blocks(p, l, n, 0);
}
static int bwrite(struct ext4_blockdev *dev, const void *p, uint64_t l, uint32_t n) {
    (void)dev;
    return blocks((void *)p, l, n, 1);
}
EXT4_BLOCKDEV_STATIC_INSTANCE(media, 512, 0, ready, bread, bwrite, ready, NULL, NULL);
static int ext;
static FATFS volume;
static int mount_drive(int writing) {
    unsigned char buf[512];
    // Unpartitioned ext4 or first primary MBR partition of type 83.
    if (blocks(buf, 0, 1, 0))
        return 1;
    if (buf[510] == 85 && buf[511] == 170 && buf[450] == 0x83) {
        uint32_t first, len;
        memcpy(&first, buf + 454, 4);
        memcpy(&len, buf + 458, 4);
        if (!first || !len || first >= sectors || len > sectors - first)
            return 1;
        base = first;
        sectors = len;
    }
    if (!base && !f_mount(&volume, "", 1))
        return 0;
    f_unmount("");
    if (blocks(buf, 2, 1, 0) || buf[56] != 0x53 || buf[57] != 0xef)
        return 1;
    if (writing && ((buf[58] & 1) == 0 || (buf[96] & 4))) {
        fputs("Clean the ext4 volume before writing\n", stderr);
        return 1;
    }
    media_iface.ph_bcnt = sectors;
    media.part_size = sectors * 512;
    int err = ext4_device_register(&media, "usb");
    if (!err)
        err = ext4_mount("usb", "/", !writing);
    if (err) {
        printf("ext4 mount: %d\n", err);
        return 1;
    }
    ext = 1;
    if (writing && (err = ext4_journal_start("/"))) {
        printf("journal: %d\n", err);
        ext4_umount("/");
        return 1;
    }
    return 0;
}
static int list(const char *path) {
    if (ext) {
        ext4_dir d;
        if (ext4_dir_open(&d, path))
            return 1;
        const ext4_direntry *e;
        while ((e = ext4_dir_entry_next(&d)))
            printf("%.*s\n", (int)e->name_length, e->name);
        return ext4_dir_close(&d);
    }
    DIR d;
    FILINFO ent;
    if (f_opendir(&d, path))
        return 1;
    int rc;
    while (!(rc = f_readdir(&d, &ent)) && *ent.fname)
        printf("%s%s\n", ent.fname, (ent.fattrib & AM_DIR) ? "/" : "");
    return f_closedir(&d) || rc;
}
static int transfer(const char *path, const char *local, int put) {
    int f = open(local, put ? O_RDONLY : O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (f < 0) {
        perror(local);
        return 1;
    }
    FIL fat;
    ext4_file e;
    if (put && ext && !ext4_fopen(&e, path, "r")) {
        ext4_fclose(&e);
        close(f);
        return 1;
    }
    int rc = ext ? ext4_fopen2(&e, path, put ? O_CREAT | O_EXCL | O_WRONLY : O_RDONLY)
                 : f_open(&fat, path, put ? FA_CREATE_NEW | FA_WRITE : FA_READ);
    if (!rc) {
        unsigned char buf[4096];
        for (;;) {
            size_t n = 0;
            UINT k = 0;
            if (put) {
                ssize_t r = read(f, buf, sizeof buf);
                if (r < 0) {
                    rc = 1;
                    break;
                }
                if (!r)
                    break;
                if (ext)
                    rc = ext4_fwrite(&e, buf, r, &n);
                else {
                    rc = f_write(&fat, buf, r, &k);
                    n = k;
                }
                if (rc || n != (size_t)r) {
                    rc = 1;
                    break;
                }
            } else {
                if (ext)
                    rc = ext4_fread(&e, buf, sizeof buf, &n);
                else {
                    rc = f_read(&fat, buf, sizeof buf, &k);
                    n = k;
                }
                if (rc || !n)
                    break;
                if (write(f, buf, n) != (ssize_t)n) {
                    rc = 1;
                    break;
                }
            }
        }
        rc |= ext ? ext4_fclose(&e) : f_close(&fat);
    }
    close(f);
    if (rc && !put)
        unlink(local);
    return rc;
}
int xfs(int, uint64_t, const char *, const char *, const char *);
int main(int argc, char **argv) {
    int ls = argc >= 2 && !strcmp(argv[1], "ls"),
        replace = argc == 4 && !strcmp(argv[1], "replace"),
        put = replace || (argc == 4 && !strcmp(argv[1], "put"));
    if (!((ls && argc <= 3) || put || (argc == 4 && !strcmp(argv[1], "get")))) {
        puts("drive ls [/folder] | drive put local /new | drive get /file local | drive replace "
             "local /existing (XFS only)");
        return 2;
    }
    const char *path = argc == 2 ? "/" : argv[put ? 3 : 2];
    if (*path != '/') {
        puts("Use a USB path starting with /");
        return 2;
    }
    fd = open("/dev/sda", put ? O_RDWR : O_RDONLY);
    if (fd < 0) {
        perror("/dev/sda");
        return 1;
    }
    off_t n = lseek(fd, 0, SEEK_END);
    if (n <= 0)
        return 1;
    sectors = n / 512;
    unsigned char header[512];
    if (blocks(header, 0, 1, 0))
        return 1;
    if (!memcmp(header, "XFSB", 4)) {
        int failed = xfs(fd, sectors, argv[1], path, ls ? NULL : argv[put ? 2 : 3]);
        if (failed)
            puts("XFS transfer failed or unsupported layout");
        return failed;
    }
    if (replace) {
        puts("replace requires XFS");
        return 1;
    }
    if (mount_drive(put)) {
        puts("Cannot mount USB volume");
        return 1;
    }
    int rc = ls ? list(path) : transfer(path, argv[put ? 2 : 3], put);
    if (ext) {
        if (put)
            rc |= ext4_journal_stop("/");
        rc |= ext4_umount("/");
    } else
        rc |= f_unmount("");
    if (put)
        rc |= fsync(fd);
    if (rc)
        fprintf(stderr, "Drive operation failed (%d)\n", rc);
    return !!rc;
}
