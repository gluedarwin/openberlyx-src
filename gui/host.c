#include "channel.h"
#include "gui.inc"
#include <dirent.h>
#include <lauxlib.h>
#include <lua.h>
#include <luajit.h>
#include <lualib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

static int project_mkdir(lua_State *L) {
    lua_pushboolean(L, !mkdir(luaL_checkstring(L, 1), 0700));
    return 1;
}
static int command_output(lua_State *L) {
    static char text[16384];
    long n = syscall(OB_LUMA_LOG, text, sizeof text);
    lua_pushlstring(L, text, n >= 0 ? n : 0);
    return 1;
}

static int listdir(lua_State *L) {
    DIR *dir = opendir(luaL_checkstring(L, 1));
    lua_newtable(L);
    if (dir) {
        struct dirent *e;
        int n = 0;
        while ((e = readdir(dir))) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
                continue;
            lua_pushstring(L, e->d_name);
            lua_rawseti(L, -2, ++n);
        }
        closedir(dir);
    }
    return 1;
}

// Read once from the immutable SDK. Only materialize the first page of
// matching names and summaries in the Store's Lua heap.
static int catalog_search(lua_State *L) {
    static char *catalog;
    const char *query = luaL_checkstring(L, 1);
    lua_newtable(L);
    if (lua_toboolean(L, 2)) {
        DIR *dir = opendir("/Home/.fix");
        if (!dir)
            return 1;
        struct dirent *entry;
        int count = 0;
        while ((entry = readdir(dir)) && count < 128) {
            if (entry->d_name[0] != '.' || entry->d_name[1] == '.' || !entry->d_name[1])
                continue;
            char file[384], path[76], version[80];
            snprintf(file, sizeof file, "/Home/.fix/%s", entry->d_name);
            FILE *f = fopen(file, "r");
            if (!f)
                continue;
            if (fgets(path, sizeof path, f) && fgets(version, sizeof version, f)) {
                path[strcspn(path, "\n")] = 0;
                version[strcspn(version, "\n")] = 0;
                char *leaf = strchr(path, '/');
                if (leaf && !strcmp(leaf + 1, entry->d_name + 1)) {
                    lua_pushfstring(L, "%s\t%s", path, version);
                    lua_rawseti(L, -2, ++count);
                }
            }
            fclose(f);
        }
        closedir(dir);
        return 1;
    }
    if (!catalog) {
        FILE *f = fopen("/usr/pkgsrc/catalog.tsv", "r");
        if (!f)
            return 1;
        catalog = malloc(2 * 1024 * 1024 + 1);
        if (catalog) {
            size_t n = fread(catalog, 1, 2 * 1024 * 1024, f);
            catalog[n] = 0;
        }
        fclose(f);
    }
    if (!catalog || !*query)
        return 1;
    size_t len = strlen(query);
    int count = 0;
    for (char *p = catalog; *p && count < 80;) {
        char *end = strchr(p, '\n');
        if (!end)
            break;
        char *tab = memchr(p, '\t', end - p);
        if (tab) {
            for (char *s = p; s + len <= tab; s++)
                if (!strncasecmp(s, query, len)) {
                    lua_pushlstring(L, p, end - p);
                    lua_rawseti(L, -2, ++count);
                    break;
                }
        }
        p = end + 1;
    }
    return 1;
}
static Draw list[MAX_DRAW];
static int count;
static int paint(lua_State *L) {
    if (count == MAX_DRAW)
        return luaL_error(L, "window command limit reached");
    Draw *d = &list[count++];
    d->kind = luaL_checkint(L, 1);
    d->x = luaL_checkint(L, 2);
    d->y = luaL_checkint(L, 3);
    d->w = luaL_checkint(L, 4);
    d->h = luaL_checkint(L, 5);
    d->color = luaL_checkint(L, 6);
    d->aux = luaL_checkint(L, 7);
    const char *s = luaL_optstring(L, 8, "");
    size_t n = strnlen(s, sizeof d->text - 1);
    while (n && ((unsigned char)s[n] & 192) == 128)
        n--;
    memcpy(d->text, s, n);
    d->text[n] = 0;
    return 0;
}
static int measure(lua_State *L) {
    const char *s = luaL_checkstring(L, 1);
    int style = luaL_optint(L, 2, 0);
    long px = syscall(OB_MEASURE, s, style);
    lua_pushinteger(L, px < 0 ? 0 : px);
    return 1;
}
static int receive(lua_State *L) {
    Event ev = {0};
    int action = luaL_optint(L, 1, 0);
    const char *port = luaL_optstring(L, 2, "");
    if (syscall(OB_PRESENT, list, count, &ev, action, port) < 0)
        return luaL_error(L, "display channel unavailable");
    count = 0;
    int v[] = {ev.kind, ev.w, ev.h, ev.x, ev.y, ev.code, ev.flags, ev.mask, ev.accent};
    for (unsigned i = 0; i < sizeof v / sizeof *v; i++)
        lua_pushinteger(L, v[i]);
    lua_pushstring(L, ev.text);
    return 10;
}
int main(int argc, char **argv) {
    lua_State *L = luaL_newstate();
    if (!L)
        return 1;
    luaL_openlibs(L);
    lua_register(L, "_listdir", listdir);
    lua_register(L, "_mkdir", project_mkdir);
    lua_register(L, "_command_output", command_output);
    lua_register(L, "_measure", measure);
    lua_register(L, "_paint", paint);
    lua_register(L, "_receive", receive);
    if (luaL_loadbuffer(L, ob, sizeof ob, "@ob.lua") || lua_pcall(L, 0, 1, 0))
        goto error;
    lua_setglobal(L, "ui");
    if (argc > 1 && !strcmp(argv[1], "--store")) {
        lua_register(L, "_catalog", catalog_search);
        if (luaL_loadbuffer(L, store, sizeof store, "@store.lua"))
            goto error;
    } else if (argc > 1) {
        if (luaL_loadfile(L, argv[1]))
            goto error;
    } else if (luaL_loadbuffer(L, demo, sizeof demo, "@demo.lua"))
        goto error;
    if (lua_pcall(L, 0, 0, 0))
        goto error;
    lua_close(L);
    return 0;
error:
    fprintf(stderr, "%s\n", lua_tostring(L, -1));
    return 1;
}
