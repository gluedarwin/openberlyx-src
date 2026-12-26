/*
 * Copyright (c) 2008-2010 Mozilla Foundation
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
 * DEALINGS IN THE SOFTWARE.
 */

// C port of Firefox parser/html/nsHtml5NamedCharacters.cpp for the OB reader.
#include <stddef.h>
#include <stdint.h>
#include <string.h>
static const char prefix[][2] = {
#include "prefix.inc"
};
static const uint16_t VALUES[][2] = {
#define NAMED_CHARACTER_REFERENCE(N, CHARS, LEN, FLAG, VALUE) {VALUE},
#include "vendor/firefox/nsHtml5NamedCharactersInclude.inc"
#undef NAMED_CHARACTER_REFERENCE
    {0, 0}};

static uint16_t const WINDOWS_1252_DATA[] = {
    0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
    0x2039, 0x0152, 0x008D, 0x017D, 0x008F, 0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
    0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178};

/**
 * To avoid having lots of pointers in the |charData| array, below,
 * which would cause us to have to do lots of relocations at library
 * load time, store all the string data for the names in one big array.
 * Then use tricks with enums to help us build an array that contains
 * the positions of each within the big arrays.
 */

static const int8_t ALL_NAMES[] = {
#define NAMED_CHARACTER_REFERENCE(N, CHARS, LEN, FLAG, VALUE) CHARS,
#include "vendor/firefox/nsHtml5NamedCharactersInclude.inc"
#undef NAMED_CHARACTER_REFERENCE
};

enum NamePositions {
    DUMMY_INITIAL_NAME_POSITION = 0,
/* enums don't take up space, so generate _START and _END */
#define NAMED_CHARACTER_REFERENCE(N, CHARS, LEN, FLAG, VALUE)                                      \
    NAME_##N##_DUMMY, /* automatically one higher than previous */                                 \
        NAME_##N##_START = NAME_##N##_DUMMY - 1, NAME_##N##_END = NAME_##N##_START + LEN + FLAG,
#include "vendor/firefox/nsHtml5NamedCharactersInclude.inc"
#undef NAMED_CHARACTER_REFERENCE
    DUMMY_FINAL_NAME_VALUE
};

static const struct {
    uint16_t pos, len;
} names[] = {
#define NAMED_CHARACTER_REFERENCE(N, CHARS, LEN, FLAG, VALUE) {NAME_##N##_START, LEN},
#include "vendor/firefox/nsHtml5NamedCharactersInclude.inc"
#undef NAMED_CHARACTER_REFERENCE
};
static int encode(unsigned cp, char *out) {
    if (cp == 0 || cp > 0x10ffff || (cp >= 0xd800 && cp < 0xe000))
        cp = 0xfffd;
    if (cp < 128) {
        out[0] = cp;
        return 1;
    }
    int len = cp < 2048 ? 2 : cp < 65536 ? 3 : 4;
    for (int i = len - 1; i > 0; i--) {
        out[i] = 128 | (cp & 63);
        cp >>= 6;
    }
    out[0] = (len == 2 ? 192 : len == 3 ? 224 : 240) | cp;
    return len;
}
// The cursor is immediately after '&'. Consume a complete character reference.
int entity(char **cursor, char *out) {
    char *s = *cursor;
    if (*s == '#') {
        char *p = s + 1;
        int radix = 10;
        if (*p == 'x' || *p == 'X') {
            p++;
            radix = 16;
        }
        char *begin = p;
        unsigned cp = 0;
        while (p - begin < 8) {
            int d = *p >= '0' && *p <= '9'   ? *p - '0'
                    : *p >= 'a' && *p <= 'f' ? *p - 'a' + 10
                    : *p >= 'A' && *p <= 'F' ? *p - 'A' + 10
                                             : 99;
            if (d >= radix)
                break;
            cp = cp * radix + d;
            p++;
        }
        if (p == begin || *p != ';')
            return 0;
        *cursor = p + 1;
        return encode(cp >= 128 && cp < 160 ? WINDOWS_1252_DATA[cp - 128] : cp, out);
    }
    int n = 0;
    while (n < 34 && s[n] && s[n] != ';')
        n++;
    if (n < 2 || s[n] != ';')
        return 0;
    int a = 0, b = sizeof names / sizeof names[0];
    while (a < b) {
        int i = (a + b) / 2;
        int diff = memcmp(s, prefix[i], 2);
        if (!diff) {
            int len = names[i].len;
            diff = memcmp(s + 2, ALL_NAMES + names[i].pos, len < n - 1 ? len : n - 1);
            if (!diff)
                diff = n - 1 - len;
        }
        if (diff > 0)
            a = i + 1;
        else if (diff < 0)
            b = i;
        else {
            unsigned x = VALUES[i][0], y = VALUES[i][1];
            *cursor = s + n + 1;
            if (x >= 0xd800 && x < 0xdc00 && y >= 0xdc00)
                return encode(65536 + ((x - 0xd800) << 10) + y - 0xdc00, out);
            int k = encode(x == 160 ? 32 : x, out);
            return k + (y ? encode(y, out + k) : 0);
        }
    }
    return 0;
}
