// CPU decoder for the pinned 16-layer FloatLM checkpoint only. The tensor
// offsets and tokenizer are precomputed. Never execute model-provided code.
#include "desktop/llm.h"
#include "vendor/bixie/weights.h"
#include <string.h>

enum { VOCAB = 50254, MERGES = 50009, CONTEXT = 128, DIM = 768, FF = 2048 };
extern const unsigned char bixie_vocab[];
static const unsigned char *piece[VOCAB];
static unsigned short bytes[256], table[131072];
static const unsigned char *rules;
static const uint16_t *model;
static float half[65536], (*keys)[CONTEXT][DIM], (*values)[CONTEXT][DIM];
static float cs[CONTEXT][32], sn[CONTEXT][32];
static bool (*poll)(void);
static unsigned u16(const unsigned char *p) {
    return p[0] + p[1] * 256;
}
static unsigned slot(unsigned a, unsigned b) {
    return ((a * 65536 + b) * 2654435761u) >> 15;
}
static void init(void) {
    if (rules)
        return;
    const unsigned char *p = bixie_vocab;
    for (int i = 0; i < VOCAB; i++) {
        piece[i] = p;
        if (u16(p) == 1)
            bytes[p[2]] = i;
        p += 2 + u16(p);
    }
    rules = p;
    for (int i = 0; i < MERGES; i++, p += 6) {
        unsigned k = slot(u16(p), u16(p + 2));
        while (table[k])
            k = (k + 1) & 131071;
        table[k] = i + 1;
    }
    for (unsigned i = 0; i < 65536; i++) {
        unsigned e = (i >> 10) & 31, m = i & 1023;
        union {
            uint32_t u;
            float f;
        } a = {((e + 112) << 23) | (m << 13)};
        float v = e ? a.f : m * 0x1p-24f;
        half[i] = i & 32768 ? -v : v;
    }
    float w = 1;
    for (int j = 0; j < 32; j++, w *= 0.74989420933f) {
        float a = w * w;
        float c =
            1 - a * (.5f - a * (1.f / 24 - a * (1.f / 720 - a * (1.f / 40320 - a / 3628800))));
        float s = w * (1 - a * (1.f / 6 - a * (1.f / 120 - a * (1.f / 5040 - a / 362880))));
        cs[0][j] = 1;
        for (int i = 1; i < CONTEXT; i++) {
            cs[i][j] = cs[i - 1][j] * c - sn[i - 1][j] * s;
            sn[i][j] = sn[i - 1][j] * c + cs[i - 1][j] * s;
        }
    }
}
static int encode(const char *s, unsigned short *ids) {
    int n = 0;
    while (*s && n < 512)
        ids[n++] = bytes[(unsigned char)*s++];
    for (;;) {
        int best = MERGES + 1, at = 0;
        for (int i = 1; i < n; i++) {
            unsigned a = ids[i - 1], b = ids[i], k = slot(a, b);
            while (table[k]) {
                const unsigned char *p = rules + (table[k] - 1) * 6;
                if (u16(p) == a && u16(p + 2) == b) {
                    if (table[k] < best) {
                        best = table[k];
                        at = i;
                    }
                    break;
                }
                k = (k + 1) & 131071;
            }
        }
        if (best > MERGES)
            return n;
        ids[at - 1] = u16(rules + (best - 1) * 6 + 4);
        for (int i = at; i < n - 1; i++)
            ids[i] = ids[i + 1];
        n--;
    }
}
static float ex(float x) {
    if (x <= -80)
        return 0;
    if (x >= 80)
        return 0x1p115f;
    int i = (int)(x * 1.44269504f);
    float r = x - i * 0.69314718f;
    union {
        unsigned u;
        float f;
    } scale = {(unsigned)(127 + i) << 23};
    return scale.f *
           (1 + r * (1 + r * (.5f + r * (1.f / 6 + r * (1.f / 24 + r * (1.f / 120 + r / 720))))));
}
static void norm(float *out, const float *in, unsigned offset) {
    float square = 0;
    for (int j = 0; j < DIM; j++)
        square += in[j] * in[j];
    float root = square / DIM + 1e-5f;
    asm("sqrtss %1,%0" : "=x"(root) : "x"(root));
    for (int j = 0; j < DIM; j++)
        out[j] = in[j] / root * half[model[offset + j]];
}
typedef float Vec __attribute__((vector_size(16)));
static bool project(float *dst, const float *x, unsigned offset, int rows, int cols) {
    const uint16_t *p = model + offset;
    for (int i = 0; i < rows; i++) {
        Vec acc = {0};
        for (int j = 0; j < cols; j += 4, p += 4) {
            Vec w = {half[p[0]], half[p[1]], half[p[2]], half[p[3]]};
            Vec v = {x[j], x[j + 1], x[j + 2], x[j + 3]};
            acc += w * v;
        }
        dst[i] = acc[0] + acc[1] + acc[2] + acc[3];
        if ((i & 63) == 63 && poll())
            return false;
    }
    return true;
}
static void rotate(float *x, int pos) {
    for (int i = 0; i < 32; i++) {
        float a = x[i], b = x[i + 32], c = cs[pos][i], s = sn[pos][i];
        x[i] = a * c - b * s;
        x[i + 32] = a * s + b * c;
    }
}
static int step(int token, int pos, bool predict, const unsigned short *prior, int count) {
    float x[DIM], h[DIM], q[DIM], a[DIM], gate[FF], up[FF], score[CONTEXT];
    for (int j = 0; j < DIM; j++)
        x[j] = half[model[EMBED + token * DIM + j]];
    for (int l = 0; l < 16; l++) {
        const unsigned *w = weights[l];
        float (*k)[DIM] = keys[l], (*v)[DIM] = values[l];
        norm(h, x, w[0]);
        if (!project(q, h, w[1], DIM, DIM) || !project(k[pos], h, w[2], DIM, DIM) ||
            !project(v[pos], h, w[3], DIM, DIM))
            return -1;
        for (int j = 0; j < DIM; j += 64) {
            rotate(q + j, pos);
            rotate(k[pos] + j, pos);
            float peak = -1e20f, sum = 0;
            for (int i = 0; i <= pos; i++) {
                float dot = 0;
                for (int t = j; t < j + 64; t++)
                    dot += q[t] * k[i][t];
                score[i] = dot * .125f;
                if (score[i] > peak)
                    peak = score[i];
            }
            for (int i = 0; i <= pos; i++) {
                score[i] = ex(score[i] - peak);
                sum += score[i];
            }
            for (int t = j; t < j + 64; t++) {
                float val = 0;
                for (int i = 0; i <= pos; i++)
                    val += score[i] * v[i][t];
                a[t] = val / sum;
            }
        }
        if (!project(h, a, w[4], DIM, DIM))
            return -1;
        for (int j = 0; j < DIM; j++)
            x[j] += h[j];
        norm(h, x, w[5]);
        if (!project(gate, h, w[6], FF, DIM) || !project(up, h, w[7], FF, DIM))
            return -1;
        for (int j = 0; j < FF; j++)
            gate[j] = up[j] * gate[j] / (1 + ex(-gate[j]));
        if (!project(h, gate, w[8], DIM, FF))
            return -1;
        for (int j = 0; j < DIM; j++)
            x[j] += h[j];
    }
    if (!predict)
        return 0;
    norm(h, x, FINAL_NORM);
    static float logits[VOCAB];
    if (!project(logits, h, HEAD, VOCAB, DIM))
        return -1;
    for (int i = count > 20 ? count - 20 : 0; i < count; i++)
        logits[prior[i]] -= 1;
    int best = 0;
    for (int i = 1; i < VOCAB; i++)
        if (logits[i] > logits[best])
            best = i;
    return best;
}
void generate(const uint16_t *data, const char *prompt, char *out, int cap, bool (*yield)(void)) {
    init();
    model = data;
    keys = (void *)((uintptr_t)data + MODEL_BYTES);
    values = keys + 16;
    poll = yield;
    char request[512] = "Question: What is the color of grass?\nAnswer: Green.\nQuestion: ";
    size_t size = strlen(request), n = strlen(prompt);
    if (n > 380)
        n = 380;
    memcpy(request + size, prompt, n);
    memcpy(request + size + n, "\nAnswer:", 9);
    unsigned short ids[512], prior[64] = {0};
    int tokens = encode(request, ids), used = 0, count = 0, start = tokens > 88 ? tokens - 88 : 0;
    *out = 0;
    int next = 0;
    for (int i = start; i < tokens; i++) {
        next = step(ids[i], i - start, i + 1 == tokens, prior, 0);
        if (next < 0)
            return;
    }
    for (int pos = tokens - start; pos < CONTEXT && next > 1 && count < 64; pos++) {
        const unsigned char *p = piece[next];
        prior[count++] = next;
        for (unsigned i = 0; i < u16(p); i++) {
            int c = p[2 + i];
            if (c == '\n' || used + 1 >= cap)
                return;
            if (c >= 32) {
                out[used++] = c;
                out[used] = 0;
            }
        }
        out[used] = 0;
        if (used && (out[used - 1] == '.' || out[used - 1] == '!' || out[used - 1] == '?'))
            return;
        if (count == 64)
            break;
        next = step(next, pos, true, prior, count);
    }
}
