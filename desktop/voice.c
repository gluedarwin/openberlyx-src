// Opt-in speaker-dependent acoustic templates, 16 kHz mono. Audio never
// leaves OB. Template matches can only open the assistant.
#include "voice.h"
#include "desktop/apps.h"
#include <string.h>
extern bool capture_enable(bool);
extern bool capture_read(int16_t *);
extern bool audio_space(void);
enum { BANDS = 10, FRAMES = 320 };
typedef struct {
    int n;
    uint8_t frame[FRAMES][BANDS];
} Pattern;
static Pattern train[3], sample;
static int trained, silent, noise = 60;
static bool listening;
static bool recording, recognizing, speaking, loading, unpacking, english_ready;
static int16_t phrase[240000];
static int samples, quiet;
static uint64_t timeout;
static uint8_t *package_data;
static const char *pack_status = "Download English • 29 MB";
static const char *feedback;
static void listen_request(void);

static uint64_t inhibit;
static const char *instructions[] = {
    "Say “Bixie” to train 1 of 3", "Say “Hey Bixie” to train 2 of 3",
    "Say “Wake up Bixie daddy's home” to train 3 of 3", "Listening for your wake phrases"};
bool bixie_listening(void) {
    return listening;
}
const char *voice_status(void) {
    if (!audio_ready())
        return "No AC97 audio device";
    if (loading || unpacking)
        return pack_status;
    if (!listening)
        return "Microphone off";
    if (recognizing)
        return "Transcribing on this device…";
    if (speaking)
        return "Speaking…";
    if (recording)
        return "Listening for your question…";
    if (feedback)
        return feedback;
    return instructions[trained];
}
void voice_toggle(void) {
    bool enable = !listening;
    bool ok = capture_enable(enable);
    listening = ok && enable;
    if (!listening) {
        trained = samples = quiet = 0;
        feedback = NULL;
        recording = recognizing = speaking = false;
        speech_stop();
        memset(phrase, 0, sizeof phrase);
        memset(train, 0, sizeof train);
    }
    memset(&sample, 0, sizeof sample);
    silent = 0;
    logline(listening ? "Bixie microphone enabled" : "Bixie microphone off");
}
static int magnitude(int x) {
    return x < 0 ? -x : x;
}
// Goertzel bins from 200 Hz through 3.4 kHz, 2*cos(w) in Q14.
static void features(uint8_t *dst, const int16_t *x) {
    static const int c[BANDS] = {32365, 31164, 29197, 26510,  23170,
                                 17121, 10126, 0,     -14876, -29197};
    int total = 1, band[BANDS];
    for (int b = 0; b < BANDS; b++) {
        int a = 0, z = 0;
        for (int i = 0; i < 80; i++) {
            int v = x[i] / 128 + (c[b] * a >> 14) - z;
            z = a;
            a = v;
        }
        int power = a * a + z * z - (c[b] * a >> 14) * z;
        int log = 0;
        for (; power > 1; power >>= 1)
            log++;
        total += band[b] = log;
    }
    for (int i = 0; i < BANDS; i++)
        dst[i] = band[i] * 256 / total;
}
static int distance(const Pattern *a, const Pattern *b) {
    if (a->n * 2 < b->n || a->n > b->n * 2)
        return 100000;
    int row[FRAMES + 1];
    row[0] = 0;
    for (int j = 1; j <= b->n; j++)
        row[j] = 1000000;
    for (int i = 0; i < a->n; i++) {
        int diag = row[0];
        row[0] = 1000000;
        for (int j = 1; j <= b->n; j++) {
            int cost = 0;
            for (int k = 0; k < BANDS; k++)
                cost += magnitude(a->frame[i][k] - b->frame[j - 1][k]);
            int v = cost + MIN(diag, MIN(row[j], row[j - 1]) + 8);
            diag = row[j];
            row[j] = v;
        }
    }
    return row[b->n] * 2 / (a->n + b->n);
}
static void listen_frame(const int16_t *x) {
    int level = 0;
    for (int i = 0; i < 80; i++)
        level += magnitude(x[i]);
    level /= 80;
    bool sound = level > MAX(160, noise * 3);
    if (!sample.n && !sound) {
        noise = (noise * 31 + level) / 32;
        return;
    }
    if (sound)
        silent = 0;
    else
        silent++;
    features(sample.frame[sample.n++], x);
    if (silent < 32 && sample.n < FRAMES)
        return;
    sample.n -= silent;
    if (sample.n >= 16 && sample.n < FRAMES) {
        if (trained < 3) {
            train[trained++] = sample;
            dirty = true;
            logline("Bixie wake sample learned");
        } else
            for (int i = 0; i < 3; i++)
                if (distance(&sample, &train[i]) < 52) {
                    bixie_open();
                    logline("Bixie wake match");
                    if (english_ready)
                        listen_request();
                    else
                        speech("Yes");
                    break;
                }
    }
    sample.n = silent = 0;
}
#include "bearssl.h"
#include "vendor/voice/model.h"
#include "kernel/work.h"
#include "web.h"
#define EN_URL                                                                                     \
    "https://files.pythonhosted.org/packages/be/63/"                                               \
    "e91c6c77a6af3049fd168e42cae868bad71e2248a8f7a3cfedfe50d95f6c/"                                \
    "pocketsphinx-5.0.4-cp311-cp311-manylinux_2_17_x86_64.manylinux2014_x86_64.whl"
enum { PACK_SIZE = 29183301 };
extern bool voice_unpack(uint8_t *, uint64_t, const uint8_t *, uint64_t);
extern void voice_mount(const char *, const uint8_t *, uint64_t);
static Work installer;
static void install_english(void) {
    uint8_t hash[32];
    br_sha256_context sha;
    br_sha256_init(&sha);
    for (int pos = 0; pos < PACK_SIZE; pos += 131072) {
        br_sha256_update(&sha, package_data + pos, MIN(131072, PACK_SIZE - pos));
        work_yield(&installer);
    }
    br_sha256_out(&sha, hash);
    pack_status = "English data failed verification";
    if (!memcmp(hash, pack_digest, 32)) {
        uint8_t *data = package_data + (32 << 20);
        unsigned offset = 0;
        for (int i = 0; i < LEN(files_en); i++) {
            const typeof(*files_en) *f = files_en + i;
            if (f->offset + f->size > PACK_SIZE || offset + f->expanded > (40 << 20) ||
                !voice_unpack(data + offset, f->expanded, package_data + f->offset, f->size))
                goto out;
            offset += f->expanded;
            work_yield(&installer);
        }
        for (int i = 0; i < LEN(files_en); i++) {
            voice_mount(files_en[i].name, data, files_en[i].expanded);
            data += files_en[i].expanded;
        }
        english_ready = true;
        pack_status = "English voice ready";
    }
out:
    logline(pack_status);
    copy(notification, pack_status);
    dirty = true;
    unpacking = false;
    work_yield(&installer);
    __builtin_unreachable();
}
static void install(void) {
    unpacking = true;
    pack_status = "Verifying English data…";
    work_start(&installer, install_english);
}
void voice_init(void *data) {
    package_data = data;
    if (data && !memcmp(data, "PK\003\004", 4))
        install();
}
static void downloaded(bool ok) {
    loading = false;
    if (ok && web_size == PACK_SIZE)
        install();
    else
        pack_status = "Download failed • Retry English";
}
void voice_download(void) {
    if (!package_data) {
        pack_status = "Voice needs 1.5 GiB RAM";
        return;
    }
    if (english_ready || loading || unpacking)
        return;
    if (!web_start(EN_URL, false, package_data, PACK_SIZE, downloaded)) {
        pack_status = "Transfer busy • Retry English";
        return;
    }
    pack_status = "Downloading English…";
    loading = true;
}
bool voice_transfer(void) {
    return loading || unpacking;
}
const char *voice_pack_status(void) {
    return pack_status;
}
void speech(const char *text) {
    if (listening && !recognizing && !recording && !speaking)
        speaking = speech_say(text);
}
static void listen_request(void) {
    samples = quiet = sample.n = silent = 0;
    feedback = NULL;
    recording = true;
    timeout = ticks + 7000;
    dirty = true;
}
void voice_talk(void) {
    if (!audio_ready())
        return;
    if (!english_ready) {
        voice_download();
        return;
    }
    if (!listening)
        voice_toggle();
    if (!listening || recognizing || speaking)
        return;
    if (recording)
        timeout = ticks;
    else
        listen_request();
}
static void finish(void) {
    recording = false;
    dirty = true;
    if (samples >= 3200) {
        recognizing = speech_recognize(phrase, samples);
        if (!recognizing)
            feedback = "Unable to start recognition";
    } else
        feedback = "No speech heard • Try Talk";
}
static void record(const int16_t *pcm) {
    int level = 0;
    for (int i = 0; i < 160; i++)
        level += magnitude(pcm[i]);
    bool sound = level / 160 > MAX(130, noise * 2);
    if (!samples && !sound)
        return;
    memcpy(phrase + samples, pcm, 320);
    samples += 160;
    quiet = sound ? 0 : quiet + 1;
    timeout = ticks + 3000;
    if (quiet >= 70 || samples == LEN(phrase))
        finish();
}
void voice_poll(void) {
    if (unpacking)
        work_resume(&installer);
    if (!listening)
        return;
    char text[381];
    int state = speech_poll(text);
    if (state > 0) {
        recognizing = speaking = false;
        inhibit = ticks + 350;
        dirty = true;
        if (state == 2) {
            memset(phrase, 0, sizeof phrase);
            samples = 0;
            if (*text)
                bixie_heard(text);
            else
                feedback = "Could not recognize speech • Try Talk";
        } else if (state == 3)
            feedback = "Voice engine failed • Try again";
    }
    if (recording && ticks >= timeout)
        finish();
    int16_t frame[160], half[80];
    for (int i = 0; i < 12 && capture_read(frame); i++) {
        if (ticks < inhibit || speaking || recognizing || setup || modal)
            continue;
        if (recording) {
            record(frame);
            continue;
        }
        for (int j = 0; j < 80; j++)
            half[j] = (frame[2 * j] + frame[2 * j + 1]) / 2;
        listen_frame(half);
    }
}
