// Opt-in speaker-dependent acoustic templates, 8 kHz mono. Audio never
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
static char script[512];
static int speech_pos, remaining, phoneme, phase;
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
    return listening ? instructions[trained] : "Microphone off";
}
void voice_toggle(void) {
    bool enable = !listening;
    bool ok = capture_enable(enable);
    listening = ok && enable;
    if (!listening) {
        trained = speech_pos = remaining = 0;
        memset(train, 0, sizeof train);
        memset(script, 0, sizeof script);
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
                    speech("Yes");
                    break;
                }
    }
    sample.n = silent = 0;
}
// Small English formant synthesizer. Each letter controls two damped
// formants with voiced or turbulent excitation. No recorded replies.
void speech(const char *text) {
    if (!listening || !sound_level)
        return;
    copy(script, text);
    speech_pos = remaining = phase = 0;
}
static int oscillator(int f, int age) {
    int p = (f * age % 48000) / 100;
    return (p < 240 ? p - 120 : 360 - p) * MAX(0, 380 - age);
}
static int next_sound(void) {
    unsigned char c = script[speech_pos++];
    if (!c)
        return 0;
    c |= 32;
    if (c == 't' && script[speech_pos] == 'h') {
        speech_pos++;
        return 'z';
    }
    if (c == 's' && script[speech_pos] == 'h') {
        speech_pos++;
        return 'x';
    }
    if (c == 'o' && script[speech_pos] == 'o') {
        speech_pos++;
        return 'u';
    }
    if (c == 'e' && script[speech_pos] == 'e') {
        speech_pos++;
        return 'i';
    }
    if (c == 'c')
        return script[speech_pos] == 'e' || script[speech_pos] == 'i' ? 's' : 'k';
    if (c == 'y')
        return 'i';
    return c;
}
static void play(void) {
    if (!script[0] || !audio_space())
        return;
    int16_t pcm[1920];
    static unsigned seed = 17;
    for (int i = 0; i < 960; i++) {
        if (!remaining) {
            phoneme = next_sound();
            if (!phoneme) {
                script[0] = 0;
                speech_pos = 0;
                break;
            }
            remaining = phoneme == ' ' ? 2800 : strchr("aeiou", phoneme) ? 5850 : 3350;
        }
        int a = 400, b = 1350, value = 0;
        switch (phoneme) {
        case 'a':
            a = 760;
            b = 1250;
            break;
        case 'e':
            a = 530;
            b = 1840;
            break;
        case 'i':
            a = 300;
            b = 2250;
            break;
        case 'o':
            a = 480;
            b = 850;
            break;
        case 'u':
            a = 310;
            b = 780;
            break;
        case 'r':
            a = 450;
            b = 1140;
            break;
        case 'n':
        case 'm':
            a = 240;
            b = 980;
            break;
        case 'l':
            a = 350;
            b = 1200;
            break;
        case 'w':
            a = 290;
            b = 650;
            break;
        default:
            break;
        }
        seed = seed * 1664525 + 1013904223;
        if (phoneme >= 'a' && phoneme <= 'z') {
            if (strchr("fsthkpxz", phoneme)) {
                value = ((int)(seed >> 16) - 32768) / 10;
                if (strchr("ktp", phoneme) && remaining > 620)
                    value = 0;
            } else
                value = (oscillator(a, phase) * 2 + oscillator(b, phase)) / 11;
        }
        value = value * MIN(320, remaining) / 320;
        pcm[i * 2] = pcm[i * 2 + 1] = value;
        phase = (phase + 1) % 380;
        remaining--;
    }
    if (script[0])
        audio_write(pcm, sizeof pcm, sound_level);
    inhibit = ticks + 350;
}
void voice_poll(void) {
    if (!listening)
        return;
    play();
    int16_t frame[80];
    for (int i = 0; i < 12 && capture_read(frame); i++)
        if (ticks >= inhibit && !script[0])
            listen_frame(frame);
}
