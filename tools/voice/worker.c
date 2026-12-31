// OB ring 3 speech service. No device handles, network or host service.
#include <pocketsphinx.h>
#include <flite.h>
#include <stdint.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>
extern cst_voice *register_cmu_us_kal(const char *);
#define CHANNEL 0x4f4256
#define MODEL "/voice/"
static int16_t pcm[16000 * 15];
static char text[1024];
static ps_decoder_t *decoder;
static int status_search;
static int init_asr(void) {
    ps_config_t *cfg = ps_config_init(NULL);
    if (!cfg)
        return -1;
    ps_config_set_str(cfg, "hmm", MODEL "en-us");
    ps_config_set_str(cfg, "lm", MODEL "en-us.lm.bin");
    ps_config_set_str(cfg, "dict", MODEL "cmudict-en-us.dict");
    ps_config_set_str(cfg, "loglevel", "ERROR");
    ps_config_set_bool(cfg, "mmap", 0);
    ps_config_set_int(cfg, "maxhmmpf", 3000);
    ps_config_set_int(cfg, "maxwpf", 12);
    // Retain comparable frame scores from the two first-pass searches.
    ps_config_set_bool(cfg, "bestpath", 0);
    decoder = ps_init(cfg);
    ps_config_free(cfg);
    if (!decoder)
        return -1;
    ps_add_word(decoder, "bixie", "B IY K S IY", 0);
    ps_add_word(decoder, "bixie(2)", "B IH K S IY", 1);
    status_search =
        ps_add_jsgf_string(
            decoder, "status",
            "#JSGF V1.0; grammar status; public <ask> = what time is it | tell me the time | "
            "what is the date | network status | system info | am i online ;") == 0;
    return 0;
}
// Compare only acoustic scores, independent of the two language models.
// Restrict the small grammar to read-only status queries. Never let a
// constrained guess open an application or read documents.
static int acoustic_score(void) {
    int acoustic = 0, frames = 0;
    for (ps_seg_t *s = ps_seg_iter(decoder); s; s = ps_seg_next(s)) {
        int a, begin, end;
        ps_seg_prob(s, &a, NULL, NULL);
        ps_seg_frames(s, &begin, &end);
        frames += end - begin + 1;
        acoustic += a;
    }
    return frames ? acoustic / frames : -1000000;
}
static int decode(const char *search, int n) {
    return ps_activate_search(decoder, search) == 0 && ps_start_utt(decoder) == 0 &&
           ps_process_raw(decoder, pcm, n, 0, 1) >= 0 && ps_end_utt(decoder) == 0;
}
static int transcribe(int n) {
    if (!decode(NULL, n))
        return 0;
    const char *result = ps_get_hyp(decoder, NULL);
    if (!result)
        result = "";
    snprintf(text, 381, "%s", result);
    if (status_search && *text && n < 4 * 16000) {
        int score = acoustic_score();
        if (score > -1000000 && decode("status", n)) {
            result = ps_get_hyp(decoder, NULL);
            if (result && *result && acoustic_score() >= score + 3)
                snprintf(text, 381, "%s", result);
        }
    }
    return 1;
}
int main(void) {
    cst_voice *voice = NULL;
    for (;;) {
        long cmd = syscall(CHANNEL, 0, 0, 0);
        if (cmd == 1) {
            if (!voice) {
                flite_init();
                voice = register_cmu_us_kal(NULL);
            }
            if (syscall(CHANNEL, 1, text, sizeof text) < 0 || !voice)
                return 2;
            cst_wave *w = flite_text_to_wave(text, voice);
            if (!w || w->num_channels != 1 || w->sample_rate != 8000)
                return 3;
            for (int j = 0; j < w->num_samples; j += 320) {
                int n = w->num_samples - j;
                if (syscall(CHANNEL, 2, w->samples + j, n > 320 ? 320 : n) < 0)
                    break;
            }
            delete_wave(w);
        } else if (cmd == 2) {
            if (!decoder && init_asr())
                return 4;
            long n = syscall(CHANNEL, 3, pcm, sizeof pcm);
            if (n < 1 || n > sizeof(pcm) / 2)
                return 5;
            if (!transcribe(n))
                return 6;
            memset(pcm, 0, n * sizeof *pcm);
            syscall(CHANNEL, 4, text, strlen(text));
            memset(text, 0, sizeof text);
        } else
            return 0;
    }
}
