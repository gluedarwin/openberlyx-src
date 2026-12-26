// A relocation-free OpenBerlyx character driver. The module entry receives
// only a kernel bounce buffer. User copies stay in the VFS.
__attribute__((section(".modinfo"), used)) static const char info[] =
    "name=full\0description=OpenBerlyx full device\0license=MIT\0vermagic=5.15.0-ob\0depends=\0";
__attribute__((section(".obdriver"), used)) int transfer_full(unsigned char *dst, int count,
                                                              int writing) {
    if (writing)
        return -28;
    for (int i = 0; i < count; i++)
        dst[i] = 0;
    return count;
}
