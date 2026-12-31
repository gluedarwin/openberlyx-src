// A private channel for the bundled ring-3 speech worker. An ordinary
// process (including a second copy of obvoice) cannot read this channel.
#include "internal.h"
#include "desktop/apps.h"
#include "desktop/voice.h"
static Task worker;
static char say[1024], transcript[381];
static int16_t *utterance;
static int count, voice_mode, pending;
static bool waiting, done, delivered;
static int16_t output[320];
extern bool audio_space(void);
static bool play(void) {
    if (!pending || !audio_space())
        return false;
    int16_t stereo[3840];
    for (int i = 0; i < pending; i++) {
        int a = output[i], b = output[i + (i + 1 < pending)];
        for (int j = 0; j < 6; j++)
            stereo[i * 12 + 2 * j] = stereo[i * 12 + 2 * j + 1] = a + (b - a) * j / 6;
    }
    audio_write(stereo, pending * 24, sound_level);
    pending = 0;
    return true;
}
long speech_call(Frame *r) {
    if (task != &worker)
        return -1;
    U p = r->si, n = r->dx;
    switch (r->di) {
    case 0:
        if (delivered)
            done = true;
        delivered = false;
        waiting = true;
        task->state = TASK_UI;
        return 0;
    case 1:
        if (voice_mode != 1 || n < strlen(say) + 1)
            return -1;
        return to_user(p, say, strlen(say) + 1);
    case 2:
        if (voice_mode != 1 || !n || n > 320 || from_user(output, p, n * 2))
            return -1;
        pending = n;
        task->state = TASK_UI;
        return 0;
    case 3:
        if (voice_mode != 2 || !utterance || n < (U)count * 2 || to_user(p, utterance, count * 2))
            return -1;
        return count;
    case 4:
        if (voice_mode != 2 || n > 380 || from_user(transcript, p, n))
            return -1;
        transcript[n] = 0;
        return 0;
    }
    return -1;
}
void speech_stop(void) {
    if (worker.pid)
        release_task(&worker);
    memset(&worker, 0, sizeof worker);
    memset(output, 0, sizeof output);
    memset(transcript, 0, sizeof transcript);
    memset(say, 0, sizeof say);
    waiting = done = delivered = false;
    voice_mode = pending = count = 0;
    utterance = NULL;
}
static bool start(int job) {
    if (voice_mode)
        return false;
    if (!worker.pid) {
        Task *old = task;
        char *argv[] = {"/bin/obvoice"};
        const Image *img = image_get(argv[0]);
        bool ok = img && !spawn(&worker, img, argv, 1, ROOT, logline);
        task = old;
        if (!ok) {
            speech_stop();
            return false;
        }
        worker.pid = 2100040;
        copy(worker.domain.name, "Bixie voice");
        logline("Bixie speech engine started");
    }
    voice_mode = job;
    return true;
}
bool speech_recognize(int16_t *src, int n) {
    if (n < 1 || n > 240000 || !start(2))
        return false;
    transcript[0] = 0;
    utterance = src;
    count = n;
    return true;
}
bool speech_say(const char *s) {
    if (!*s || !audio_ready() || !sound_level || !start(1))
        return false;
    copy(say, s);
    return true;
}
int speech_poll(char *dest) {
    int job = voice_mode;
    if (!job)
        return 0;
    if (pending) {
        if (!play())
            return -1;
        worker.state = TASK_RUN;
    }
    if (waiting && !done) {
        worker.regs.ax = job;
        delivered = true;
        waiting = false;
        worker.state = TASK_RUN;
    }
    if (worker.state == TASK_RUN) {
        Task *old = task;
        run_task(&worker, 6);
        task = old;
    }
    if (worker.state != TASK_RUN && worker.state != TASK_UI) {
        logline(fmt("Speech worker failed %d, peak %d KiB", worker.status, worker.peak * 4));
        speech_stop();
        return 3;
    }
    if (!done)
        return -1;
    if (job == 2)
        strcopy(dest, transcript, 381);
    logline(job == 1 ? "Bixie spoken reply complete" : "Bixie transcription complete");
    voice_mode = 0;
    done = false;
    utterance = NULL;
    return job;
}
