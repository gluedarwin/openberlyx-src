#ifndef OB_LLM
#define OB_LLM
#include "kernel/native.h"
void generate(const uint16_t *model, const char *prompt, char *answer, int capacity,
              bool (*yield)(void));
#endif
