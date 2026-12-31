#ifndef OB_QWEN_H
#define OB_QWEN_H
#include <stdbool.h>
#include <stdint.h>
typedef struct {
    uint32_t block, type;
} Tensor;
typedef struct {
    Tensor attn_norm, query, key, value, q_bias, k_bias, v_bias, output, ffn_norm, gate, up, down;
} Block;
typedef struct {
    const char *label, *url;
    uint64_t bytes;
    uint8_t sha[32];
    int layers, dim, ff, heads, groups, vocab, tokens, merges, rules;
    Tensor embedding, head, norm;
    Block layer[64];
} Qwen;
extern const Qwen qwen[6];
uint64_t qwen_space(const Qwen *);
bool qwen_reply(const Qwen *, void *, const char *, char *, int, bool (*)(void));
#endif
