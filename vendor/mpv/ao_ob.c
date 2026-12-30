// SPDX-License-Identifier: GPL-2.0-or-later
#include "ao.h"
#include "audio/format.h"
#include "internal.h"
#include <fcntl.h>
#include <unistd.h>
static int init(struct ao *ao) {
    int fd = open("/dev/dsp", O_WRONLY);
    if (fd < 0)
        return -1;
    *(int *)ao->priv = fd;
    ao->format = AF_FORMAT_S16;
    ao->samplerate = 48000;
    mp_chmap_from_channels(&ao->channels, 2);
    ao->device_buffer = 1024;
    return 0;
}
static bool play(struct ao *ao, void **data, int samples) {
    const unsigned char *p = data[0];
    for (int n = samples * 4; n > 0;) {
        int put = write(*(int *)ao->priv, p, n);
        if (put <= 0)
            return false;
        n -= put;
        p += put;
    }
    return true;
}
static void uninit(struct ao *ao) {
    close(*(int *)ao->priv);
}
static void state(struct ao *ao, struct mp_pcm_state *st) {
    // The PCM device applies backpressure when both DMA slots are full.
    st->free_samples = ao->device_buffer;
    st->queued_samples = 0;
    st->delay = 0;
}
static void noop(struct ao *ao) {}
static bool pause_output(struct ao *ao, bool paused) {
    return true;
}
const struct ao_driver audio_out_ob = {.description = "OpenBerlyx PCM",
                                       .name = "ob",
                                       .init = init,
                                       .uninit = uninit,
                                       .write = play,
                                       .get_state = state,
                                       .set_pause = pause_output,
                                       .reset = noop,
                                       .start = noop,
                                       .priv_size = sizeof(int)};
