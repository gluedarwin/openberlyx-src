// Qwen2.5 Instruct decoder. Only use after checking the entire pinned GGUF.
// Shapes, strides and offsets are checked at packaging time in layouts.py.
#include "qwen.h"
#include <string.h>
const Qwen qwen[] = {
#include "vendor/bixie/layouts.inc"
};
enum { CTX = 384, D = 5120, F = 27648, N = 151643, SLOTS = 1 << 19 };
typedef struct {
    int a, b, id;
} Rule;
typedef struct {
    const uint8_t *token[N];
    unsigned len[N];
    int raw[256], lookup[SLOTS], hash[SLOTS];
    Rule rules[151387];
    float half[65536], cosine[CTX][64], sine[CTX][64];
    float x[D], h[D], q[D], a[D], gate[F], up[F], row[F];
    float cache[];
} Workspace;
static Workspace *w;
static const Qwen *m;
static const uint8_t *base;
static bool (*pause_cpu)(void);
static int hd, kv;
uint64_t qwen_space(const Qwen *q) {
    return q->bytes + sizeof(Workspace) + 4ULL * (N + 3) +
           8ULL * CTX * q->layers * (q->dim / q->heads) * q->groups;
}
static const uint8_t *ptr(Tensor t) {
    return base + 32ULL * t.block;
}
static unsigned u16(const uint8_t *p) {
    return p[0] + p[1] * 256u;
}
static const uint8_t *string(const uint8_t **p, unsigned *size) {
    const uint8_t *s = *p;
    *size = u16(s);
    *p += 8 + *size;
    return s + 8;
}
static unsigned index_of(const uint8_t *s, unsigned n) {
    unsigned h = 2166136261u;
    for (unsigned i = 0; i < n; i++)
        h = (h ^ s[i]) * 16777619u;
    h &= SLOTS - 1;
    while (w->lookup[h]) {
        int id = w->lookup[h] - 1;
        if (n == w->len[id] && !memcmp(s, w->token[id], n))
            break;
        h = (h + 1) & (SLOTS - 1);
    }
    return h;
}
static unsigned pair(int a, int b) {
    unsigned p = ((unsigned)a * 0x91507b5du + (unsigned)b * 0x737f9333u) & (SLOTS - 1);
    while (w->hash[p]) {
        Rule *r = &w->rules[w->hash[p] - 1];
        if (r->a == a && r->b == b)
            break;
        p = (p + 1) & (SLOTS - 1);
    }
    return p;
}
static int decode_byte(unsigned u) {
    if (u < 256)
        return u;
    u -= 256;
    return u < 33 ? u : u < 67 ? u - 33 + 127 : 173;
}
static int codepoint(const uint8_t **ptr) {
    const uint8_t *s = *ptr;
    int a = *s++;
    if (a >= 192)
        a = ((a & 31) << 6) | (*s++ & 63);
    *ptr = s;
    return a;
}
static bool tokenize_init(void) {
    const uint8_t *p = base + m->tokens;
    memset(w->lookup, 0, sizeof w->lookup);
    memset(w->hash, 0, sizeof w->hash);
    for (int i = 0; i < N; i++) {
        const uint8_t *s = string(&p, &w->len[i]);
        w->token[i] = s;
        w->lookup[index_of(s, w->len[i])] = i + 1;
        unsigned ch = codepoint(&s);
        if (s == p)
            w->raw[decode_byte(ch)] = i;
        if (!(i & 1023) && pause_cpu())
            return false;
    }
    p = base + m->merges;
    for (int i = 0; i < m->rules; i++) {
        unsigned n;
        const uint8_t *s = string(&p, &n);
        uint8_t joined[1024];
        unsigned k = 0;
        while (k < n && s[k] != ' ')
            k++;
        if (!k || k + 1 >= n || n > sizeof joined)
            return false;
        int a = w->lookup[index_of(s, k)] - 1, b = w->lookup[index_of(s + k + 1, n - k - 1)] - 1;
        memcpy(joined, s, k);
        memcpy(joined + k, s + k + 1, n - k - 1);
        int id = w->lookup[index_of(joined, n - 1)] - 1;
        if (a < 0 || b < 0 || id < 0)
            return false;
        w->rules[i] = (Rule){a, b, id};
        w->hash[pair(a, b)] = i + 1;
        if (!(i & 511) && pause_cpu())
            return false;
    }
    return true;
}
static int encode(const char *s, int *ids) {
    int n = 0;
    while (*s && n < 380)
        ids[n++] = w->raw[(uint8_t)*s++];
    while (n > 1) {
        int best = 0, at = 0;
        for (int i = 1; i < n; i++) {
            int r = w->hash[pair(ids[i - 1], ids[i])];
            if (r && (!best || r < best)) {
                best = r;
                at = i;
            }
        }
        if (!best)
            break;
        ids[at - 1] = w->rules[best - 1].id;
        for (int i = at; i < n - 1; i++)
            ids[i] = ids[i + 1];
        n--;
    }
    return n;
}
static float root(float x) {
    asm("sqrtss %1,%0" : "=x"(x) : "x"(x));
    return x;
}
static float expf_fast(float x) {
    if (x <= -80)
        return 0;
    if (x >= 80)
        return 0x1p115f;
    int i = (int)(x * 1.44269504f);
    float r = x - i * .69314718f;
    union {
        unsigned u;
        float f;
    } a = {(unsigned)(127 + i) << 23};
    return a.f *
           (1 + r * (1 + r * (.5f + r * (1.f / 6 + r * (1.f / 24 + r * (1.f / 120 + r / 720))))));
}
static void tables(void) {
    for (int i = 0; i < 65536; i++) {
        unsigned e = (i >> 10) & 31, frac = i & 1023;
        union {
            uint32_t u;
            float f;
        } a = {((e + 112) << 23) | (frac << 13)};
        float f = e ? a.f : frac * 0x1p-24f;
        w->half[i] = i & 32768 ? -f : f;
    }
    float freq = 1;
    for (int j = 0; j < hd / 2; j++, freq *= hd == 64 ? 0.64938163158f : 0.80584218776f) {
        float a = freq * freq;
        float c =
            1 - a * (.5f - a * (1.f / 24 - a * (1.f / 720 - a * (1.f / 40320 - a / 3628800))));
        float s = freq * (1 - a * (1.f / 6 - a * (1.f / 120 - a * (1.f / 5040 - a / 362880))));
        w->cosine[0][j] = 1;
        w->sine[0][j] = 0;
        for (int i = 1; i < CTX; i++) {
            w->cosine[i][j] = w->cosine[i - 1][j] * c - w->sine[i - 1][j] * s;
            w->sine[i][j] = w->sine[i - 1][j] * c + w->cosine[i - 1][j] * s;
        }
    }
}
static void rotate(float *v, int n, int pos) {
    for (int off = 0; off < n; off += hd)
        for (int i = 0; i < hd / 2; i++) {
            float a = v[off + i], b = v[off + i + hd / 2], c = w->cosine[pos][i],
                  s = w->sine[pos][i];
            v[off + i] = a * c - b * s;
            v[off + i + hd / 2] = a * s + b * c;
        }
}
static void norm(float *out, const float *x, Tensor t) {
    float n = 0;
    for (int j = 0; j < m->dim; j++)
        n += x[j] * x[j];
    float scale = 1 / root(n / m->dim + 1e-6f);
    const float *v = (const float *)ptr(t);
    for (int j = 0; j < m->dim; j++)
        out[j] = x[j] * scale * v[j];
}
static int stride(int ty, int n) {
    if (ty == 14)
        return n / 256 * 210;
    return n / 32 * (ty == 8 ? 34 : ty == 2 ? 18 : 20);
}
static void unpack(float *dst, const uint8_t *p, int ty, int n) {
    if (ty == 14) { // Q6_K. Four groups of 32 share each high-bit plane.
        for (int b = 0; b < n; b += 256, p += 210) {
            float d = w->half[u16(p + 208)];
            for (int h = 0; h < 2; h++)
                for (int g = 0; g < 4; g++) {
                    const uint8_t *lo = p + 64 * h + (g & 1) * 32, *hi = p + 128 + 32 * h;
                    const int8_t *scale = (const int8_t *)(p + 192 + 8 * h + 2 * g);
                    for (int j = 0; j < 32; j++) {
                        int v = ((lo[j] >> (4 * (g / 2))) & 15) | (((hi[j] >> (2 * g)) & 3) << 4);
                        dst[b + 128 * h + 32 * g + j] = d * scale[j / 16] * (v - 32);
                    }
                }
        }
        return;
    }
    for (int b = 0; b < n; b += 32) {
        float d = w->half[u16(p)];
        p += 2;
        if (ty == 8) {
            for (int j = 0; j < 32; j++)
                dst[b + j] = d * (int8_t)p[j];
            p += 32;
        } else {
            float z = ty == 2 ? -8 * d : w->half[u16(p)];
            if (ty == 3)
                p += 2;
            for (int j = 0; j < 16; j++) {
                dst[b + j] = z + d * (p[j] & 15);
                dst[b + j + 16] = z + d * (p[j] >> 4);
            }
            p += 16;
        }
    }
}
typedef float Vec __attribute__((vector_size(16), aligned(4), may_alias));
static bool mat(float *out, Tensor t, const float *x, int rows, int n) {
    const uint8_t *p = ptr(t);
    int step = stride(t.type, n);
    for (int i = 0; i < rows; i++, p += step) {
        unpack(w->row, p, t.type, n);
        Vec acc = {0};
        for (int j = 0; j < n; j += 4)
            acc += *(const Vec *)(x + j) * *(const Vec *)(w->row + j);
        out[i] = acc[0] + acc[1] + acc[2] + acc[3];
        if (!(i & 31) && pause_cpu())
            return false;
    }
    return true;
}
static void bias(float *x, Tensor t, int n) {
    const float *p = (const float *)ptr(t);
    for (int i = 0; i < n; i++)
        x[i] += p[i];
}
static int step(int id, int pos, bool predict) {
    float *x = w->x, *h = w->h, *q = w->q, *a = w->a;
    int d = m->dim, f = m->ff;
    unpack(x, ptr(m->embedding) + (uint64_t)id * stride(m->embedding.type, d), m->embedding.type,
           d);
    for (int l = 0; l < m->layers; l++) {
        const Block *b = m->layer + l;
        float *k = w->cache + l * CTX * kv * 2, *v = k + CTX * kv;
        norm(h, x, b->attn_norm);
        if (!mat(q, b->query, h, d, d) || !mat(k + pos * kv, b->key, h, kv, d) ||
            !mat(v + pos * kv, b->value, h, kv, d))
            return -1;
        bias(q, b->q_bias, d);
        bias(k + pos * kv, b->k_bias, kv);
        bias(v + pos * kv, b->v_bias, kv);
        rotate(q, d, pos);
        rotate(k + pos * kv, kv, pos);
        for (int head = 0; head < m->heads; head++) {
            int j = head * hd, group = (head / (m->heads / m->groups)) * hd;
            float score[CTX], peak = -1e20f, sum = 0;
            for (int t = 0; t <= pos; t++) {
                float dot = 0;
                for (int i = 0; i < hd; i++)
                    dot += q[j + i] * k[t * kv + group + i];
                score[t] = dot / root(hd);
                if (score[t] > peak)
                    peak = score[t];
            }
            for (int t = 0; t <= pos; t++)
                sum += (score[t] = expf_fast(score[t] - peak));
            for (int i = 0; i < hd; i++) {
                float acc = 0;
                for (int t = 0; t <= pos; t++)
                    acc += score[t] * v[t * kv + group + i];
                a[j + i] = acc / sum;
            }
            if (pause_cpu())
                return -1;
        }
        if (!mat(h, b->output, a, d, d))
            return -1;
        for (int i = 0; i < d; i++)
            x[i] += h[i];
        norm(h, x, b->ffn_norm);
        if (!mat(w->gate, b->gate, h, f, d) || !mat(w->up, b->up, h, f, d))
            return -1;
        for (int i = 0; i < f; i++)
            w->gate[i] *= w->up[i] / (1 + expf_fast(-w->gate[i]));
        if (!mat(h, b->down, w->gate, d, f))
            return -1;
        for (int i = 0; i < d; i++)
            x[i] += h[i];
    }
    if (!predict)
        return 0;
    norm(h, x, m->norm);
    // The scratch space after the last KV vector is reserved for logits.
    float *scores = w->cache + 2 * CTX * m->layers * kv;
    if (!mat(scores, m->head, h, N + 3, d))
        return -1;
    int best = 0;
    for (int i = 1; i < N + 3; i++)
        if (scores[i] > scores[best])
            best = i;
    return best;
}
bool qwen_reply(const Qwen *spec, void *data, const char *prompt, char *out, int cap,
                bool (*check)(void)) {
    m = spec;
    base = data;
    w = (Workspace *)(base + m->bytes);
    pause_cpu = check;
    hd = m->dim / m->heads;
    kv = hd * m->groups;
    tables();
    if (!tokenize_init())
        return false;
    int ids[512], n = 0;
    ids[n++] = 151644;
    n += encode("user\n", ids + n);
    int words = encode(prompt, ids + n);
    n += words > 260 ? 260 : words;
    ids[n++] = 151645;
    n += encode("\n", ids + n);
    ids[n++] = 151644;
    n += encode("assistant\n", ids + n);
    int used = 0, next = -1;
    out[0] = 0;
    for (int i = 0; i < n; i++) {
        next = step(ids[i], i, i == n - 1);
        if (next < 0)
            return false;
    }
    for (int i = n; i < CTX && i < n + 112 && next < N; i++) {
        const uint8_t *s = w->token[next], *end = s + w->len[next];
        while (s < end && used < cap - 1) {
            int b = decode_byte(codepoint(&s));
            if (b >= 32 || b == '\n' || b == '\t')
                out[used++] = b;
        }
        out[used] = 0;
        if (used == cap - 1)
            break;
        next = step(next, i, true);
        if (next < 0)
            return false;
    }
    return true;
}
