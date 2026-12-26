// ICH AC'97 bus master, analog line out, signed stereo PCM at 48 kHz.
// A bounded two-buffer queue keeps user pages out of DMA descriptors.
#include "kernel/native.h"
static uint16_t mixer, bus;
static struct {
    uint32_t addr, len;
} descriptors[32] __attribute__((aligned(16)));
static int16_t pcm[2][4096] __attribute__((aligned(16)));
static unsigned last;
static bool playing;
bool audio_ready(void) {
    return bus != 0;
}
void audio_init(void) {
    int slot = find_pci(0x24158086);
    if (slot < 0)
        return;
    unsigned a = pci(slot, 16), b = pci(slot, 20);
    if (!(a & 1) || !(b & 1) || a > 65535 || b > 65535)
        return;
    enable_pci(slot);
    mixer = a & ~3;
    bus = b & ~3;
    outl(bus + 0x2c, 2);
    clock_poll();
    uint64_t t = ticks + 400;
    while (!(inl(bus + 0x30) & 256) && ticks < t)
        clock_poll();
    if (!(inl(bus + 0x30) & 256)) {
        bus = 0;
        return;
    }
    outw(mixer, 0);
    outw(mixer + 0x26, 0);
    outw(mixer + 0x18, 0x0808);
    outw(mixer + 2, 0);
    outw(mixer + 4, 0);
    outb(bus + 0x1b, 2);
    outl(bus + 0x10, (uintptr_t)descriptors);
    logline("AC97 analog output 48000 Hz");
}
int audio_write(const void *src, int bytes, int volume) {
    if (!bus || bytes < 4 || bytes % 4 || bytes > 8192)
        return -22;
    clock_poll();
    uint64_t until = ticks + 500;
    while (playing && inb(bus + 0x14) != last && !(inw(bus + 0x16) & 1)) {
        clock_poll();
        if (ticks >= until)
            return -5;
    }
    if (!playing || inw(bus + 0x16) & 1) {
        outb(bus + 0x1b, 2);
        outl(bus + 0x10, (uintptr_t)descriptors);
        last = 0;
    } else
        last = (last + 1) % 32;
    int16_t *out = pcm[last % 2];
    const int16_t *s = src;
    for (int i = 0; i < bytes / 2; i++)
        out[i] = s[i] * volume / 100;
    descriptors[last].addr = (uintptr_t)out;
    descriptors[last].len = bytes / 2;
    asm volatile("mfence" ::: "memory");
    outb(bus + 0x15, last);
    outb(bus + 0x1b, 1);
    playing = true;
    return bytes;
}
void audio_tone(int volume) {
    static int16_t wave[3840];
    for (int i = 0; i < 1920; i++) {
        int phase = (i * 660 % 48000) / 100;
        wave[2 * i] = wave[2 * i + 1] = (phase < 240 ? phase - 120 : 360 - phase) * 80;
    }
    audio_write(wave, sizeof wave, volume);
    audio_write(wave, sizeof wave, volume);
}
