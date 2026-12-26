/* The page runs in a separate address space without filesystem access.
 * No std, os, native modules or host callbacks are registered in QuickJS. */
#include "web.h"
#include "channel.h"
#include "quickjs.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_GIF
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_MAX_DIMENSIONS 4096
#define STB_IMAGE_IMPLEMENTATION
#include "vendor/sdk/stb_image.h"
static const char engine[] = {
#include "page.inc"
    0};
static const char typed[] = {
#include "typed.inc"
    0};
static unsigned char body[8388609];
static WebRun runs[WEB_RUNS];
static int used;
static int integer(JSContext *ctx, JSValueConst v) {
    int32_t n = 0;
    JS_ToInt32(ctx, &n, v);
    return n;
}
static JSValue host(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv, int kind) {
    (void)self;
    long result = -1;
    if (kind == COMMIT) {
        if (argc != 1)
            return JS_NULL;
        int height = integer(ctx, argv[0]);
        result = syscall(PAGE_IO, COMMIT, runs, used, height);
        used = 0;
        return JS_NewInt32(ctx, result);
    }
    if (kind == 0) {
        if (argc != 9 || used >= WEB_RUNS)
            return JS_FALSE;
        WebRun row = {.kind = integer(ctx, argv[0]),
                      .x = integer(ctx, argv[1]),
                      .y = integer(ctx, argv[2]),
                      .w = integer(ctx, argv[3]),
                      .h = integer(ctx, argv[4]),
                      .color = integer(ctx, argv[5]),
                      .style = integer(ctx, argv[6]),
                      .link = integer(ctx, argv[7])};
        const char *str = JS_ToCString(ctx, argv[8]);
        if (!str)
            return JS_EXCEPTION;
        size_t n = strnlen(str, sizeof row.text - 1);
        while (n && ((unsigned char)str[n] & 192) == 128)
            n--;
        memcpy(row.text, str, n);
        JS_FreeCString(ctx, str);
        if (used >= WEB_RUNS)
            return JS_FALSE;
        runs[used++] = row;
        return JS_TRUE;
    }
    if (argc < 1)
        return JS_NULL;
    const char *s = JS_ToCString(ctx, argv[0]);
    if (!s)
        return JS_EXCEPTION;
    JSValue value = JS_UNDEFINED;
    if (kind == OB_MEASURE && argc == 2)
        result = syscall(OB_MEASURE, s, integer(ctx, argv[1]));
    if (kind == ENTITY) {
        char decoded[9] = {0};
        if (syscall(PAGE_IO, ENTITY, s, decoded) > 0)
            value = JS_NewString(ctx, decoded);
        else
            value = JS_NewString(ctx, s);
    }
    if (kind == LINK)
        result = syscall(PAGE_IO, LINK, s);
    if (kind == RESOURCE || kind == BITMAP) {
        long size = syscall(PAGE_IO, RESOURCE, s, body, sizeof body - 1);
        value = JS_NULL;
        if (size > 0 && kind == RESOURCE)
            value = JS_NewStringLen(ctx, (char *)body, size);
        if (size > 0 && kind == BITMAP) {
            int w, h, channels;
            if (stbi_info_from_memory(body, size, &w, &h, &channels) && w > 0 && h > 0 &&
                w <= 4096 && h <= 4096 && w * h <= 4 * WEB_PIXELS) {
                unsigned char *src = stbi_load_from_memory(body, size, &w, &h, &channels, 4);
                if (src) {
                    int k = 1;
                    while (w / k > 960 || h / k > 768)
                        k++;
                    int dw = w / k, dh = h / k;
                    for (int y = 0; y < dh; y++)
                        for (int x = 0; x < dw; x++) {
                            const unsigned char *p = src + 4 * (y * k * w + x * k);
                            uint32_t c = (uint32_t)p[3] << 24 | p[0] << 16 | p[1] << 8 | p[2];
                            memcpy(src + 4 * (y * dw + x), &c, 4);
                        }
                    long idx = syscall(PAGE_IO, BITMAP, src, dw, dh);
                    stbi_image_free(src);
                    if (idx >= 0) {
                        value = JS_NewArray(ctx);
                        JS_SetPropertyUint32(ctx, value, 0, JS_NewInt32(ctx, idx));
                        JS_SetPropertyUint32(ctx, value, 1, JS_NewInt32(ctx, dw));
                        JS_SetPropertyUint32(ctx, value, 2, JS_NewInt32(ctx, dh));
                    }
                }
            }
        }
    }
    JS_FreeCString(ctx, s);
    return JS_IsUndefined(value) ? JS_NewInt32(ctx, result) : value;
}
int main(int argc, char **argv) {
    long size = syscall(PAGE_IO, SOURCE, body, sizeof body - 1);
    if (size < 0 || argc < 4)
        return 1;
    JSRuntime *rt = JS_NewRuntime();
    if (!rt)
        return 2;
    JS_SetMemoryLimit(rt, 24 * 1024 * 1024);
    JS_SetMaxStackSize(rt, 256 * 1024);
    JSContext *ctx = JS_NewContext(rt);
    if (!ctx)
        return 3;
    JSValue g = JS_GetGlobalObject(ctx);
    if (strstr((char *)body, "typescript") || strstr((char *)body, "/tsx") ||
        strstr((char *)body, "/jsx")) {
        JSValue compiled = JS_Eval(ctx, typed, sizeof typed - 1, "typed.js", JS_EVAL_TYPE_GLOBAL);
        if (JS_IsException(compiled))
            JS_FreeValue(ctx, JS_GetException(ctx));
        JS_FreeValue(ctx, compiled);
    }
    JS_SetPropertyStr(ctx, g, "sourceHTML", JS_NewStringLen(ctx, (char *)body, size));
    JS_SetPropertyStr(ctx, g, "innerWidth", JS_NewInt32(ctx, atoi(argv[1])));
    JS_SetPropertyStr(ctx, g, "innerHeight", JS_NewInt32(ctx, atoi(argv[3])));
    JS_SetPropertyStr(ctx, g, "pageURL", JS_NewString(ctx, argv[2]));
    const char *names[] = {"emit", "measure", "decode", "asset", "bitmap", "link", "present"};
    int ids[] = {0, OB_MEASURE, ENTITY, RESOURCE, BITMAP, LINK, COMMIT};
    for (int i = 0; i < 7; i++)
        JS_SetPropertyStr(
            ctx, g, names[i],
            JS_NewCFunctionMagic(ctx, host, names[i], 0, JS_CFUNC_generic_magic, ids[i]));
    JSValue out = JS_Eval(ctx, engine, sizeof engine - 1, "web.js", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(out)) {
        JSValue exc = JS_GetException(ctx);
        const char *s = JS_ToCString(ctx, exc);
        if (s)
            syscall(PAGE_IO, ERROR_LOG, s);
        return 4;
    }
    return 0;
}
