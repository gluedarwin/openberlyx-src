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

// AC'97 PCM-in BDL. Capture is opt-in. Complete 10 ms buffers are copied
// before returning their descriptors to the controller.
static struct {
    uint32_t addr, len;
} capture[32] __attribute__((aligned(16)));
static int16_t samples[32][960] __attribute__((aligned(16)));
static int reader;
bool capture_enable(bool enable) {
    if (!bus)
        return false;
    outb(bus + 0xb, 0);
    outb(bus + 0xb, 2);
    for (int i = 0; i < 5000 && (inb(bus + 0xb) & 2); i++)
        asm volatile("pause");
    if (inb(bus + 0xb) & 2)
        return false;
    memset(samples, 0, sizeof samples);
    if (!enable) {
        outw(mixer + 0x1c, 0x8000);
        return true;
    }
    outw(mixer + 0x1a, 0); // both ADC channels from microphone
    outw(mixer + 0x1c, 0x0808);
    reader = 0;
    for (int i = 0; i < 32; i++) {
        capture[i].addr = (uintptr_t)samples[i];
        capture[i].len = 960;
    }
    asm volatile("mfence" ::: "memory");
    outl(bus, (uintptr_t)capture);
    outb(bus + 5, 31);
    outb(bus + 0xb, 1);
    return true;
}
bool capture_read(int16_t *mono) {
    if (!bus || inb(bus + 4) == reader)
        return false;
    asm volatile("lfence" ::: "memory");
    for (int i = 0; i < 80; i++) {
        int sum = 0;
        for (int j = 0; j < 6; j++)
            sum += samples[reader][12 * i + j * 2];
        mono[i] = sum / 6;
    }
    outb(bus + 5, reader);
    reader = (reader + 1) & 31;
    return true;
}
bool audio_space(void) {
    return bus && (!playing || inb(bus + 0x14) == last || (inw(bus + 0x16) & 1));
}
