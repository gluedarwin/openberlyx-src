#include "abi.h"
#include "desktop/draw.h"
#include "internal.h"
// Line mode uses the shell scrollback. Noncanonical programs get a bounded
// text grid and individual keys, without an extra pixel buffer.
enum { ROWS = 20, COLS = 80 };
static struct {
    Task *owner;
    unsigned tty[9];
    char cell[ROWS][COLS + 1];
    int x, y, rows, state, param[6], index, save_x, save_y;
} *terminals;
unsigned *tty_uid, *tty_gid;
void allocate_tty(void) {
    terminals = boot_array(CLI_COUNT + 1, sizeof *terminals);
    tty_uid = boot_array(CLI_COUNT + 1, sizeof *tty_uid);
    tty_gid = boot_array(CLI_COUNT + 1, sizeof *tty_gid);
}
#define vt terminals[cli_session]
static void blank(int row) {
    memset(vt.cell[row], ' ', COLS);
}

void tty_reset(void) {
    tty_uid[cli_session] = tty_gid[cli_session] = 1000;
    memset(&vt, 0, sizeof vt);
    vt.tty[0] = 0x500;
    vt.tty[1] = 5;
    vt.tty[2] = 0xbf;
    vt.tty[3] = 0x8a3b;
    byte cc[] = {3, 28, 127, 21, 4, 0, 1, 0, 17, 19, 26, 0, 18, 15, 23, 22};
    memcpy((byte *)vt.tty + 17, cc, sizeof cc);
    vt.rows = height <= 720 ? 15 : ROWS;
}
bool tty_raw(void) {
    return vt.owner && vt.owner->pid && vt.owner->console == cli_session && vt.owner->state != TASK_ZOMBIE;
}
bool tty_echo(void) {
    return !!(vt.tty[3] & 8);
}
int tty_control(U request, U addr) {
    if (request == 0x5429)
        return to_user(addr, &task->domain.sid, 4);
    if (request == 0x540e || request == 0x5422)
        return task->domain.uid ? -1 : 0;
    if (request == 0x5410) {
        int pg;
        if (from_user(&pg, addr, 4))
            return -14;
        if (pg != task->pid && pg != task->domain.pgid)
            return -1;
        task->domain.pgid = pg;
        return 0;
    }
    if (request == 0x540b) {
        if (addr > 2)
            return -22;
        if (addr != 1)
            task->ninput = 0;
        return 0;
    }
    if (request == 0x5409 && addr == 1)
        return 0;
    if (request == 0x5413) {
        uint16_t dims[] = {vt.rows, COLS, 0, 0};
        return to_user(addr, dims, 8);
    }
    if (request == 0x540f)
        return to_user(addr, &task->pid, 4);
    if (request == 0x541b)
        return to_user(addr, &task->ninput, 4);
    if (request == 0x5401)
        return to_user(addr, vt.tty, sizeof vt.tty);
    if (request >= 0x5402 && request <= 0x5404) {
        if (task->pid == 101)
            return -25;
        if (from_user(vt.tty, addr, sizeof vt.tty))
            return -14;
        if (vt.tty[3] & 2) {
            vt.owner = NULL;
            dirty = true;
        } else if (!vt.owner) {
            vt.owner = task;
            vt.x = vt.y = vt.state = 0;
            for (int j = 0; j < vt.rows; j++)
                blank(j);
            logline("Terminal raw mode");
        }
        return 0;
    }
    return -25;
}
static void scroll(void) {
    if (vt.y < vt.rows)
        return;
    memmove(vt.cell, vt.cell + 1, (vt.rows - 1) * sizeof vt.cell[0]);
    vt.y = vt.rows - 1;
    blank(vt.y);
}
static void csi(char op) {
    int n = vt.param[0], step = MAX(1, n), x = MIN(vt.x, COLS - 1);
    switch (op) {
    case 'A':
        vt.y -= step;
        break;
    case 'B':
        vt.y += step;
        break;
    case 'C':
        vt.x += step;
        break;
    case 'D':
        vt.x -= step;
        break;
    case 'G':
        vt.x = step - 1;
        break;
    case 'd':
        vt.y = step - 1;
        break;
    case 'H':
    case 'f':
        vt.y = step - 1;
        vt.x = vt.param[1] - 1;
        break;
    case 's':
        vt.save_x = x;
        vt.save_y = vt.y;
        break;
    case 'u':
        vt.x = vt.save_x;
        vt.y = vt.save_y;
        break;
    case 'J':
        if (n == 2 || n == 3) {
            for (int i = 0; i < vt.rows; i++)
                blank(i);
            break;
        }
        if (n == 0)
            for (int i = vt.y + 1; i < vt.rows; i++)
                blank(i);
        if (n == 1)
            for (int i = 0; i < vt.y; i++)
                blank(i);
        __attribute__((fallthrough));
    case 'K':
        if (n == 2)
            blank(vt.y);
        else if (n == 1)
            memset(vt.cell[vt.y], ' ', x + 1);
        else
            memset(vt.cell[vt.y] + x, ' ', COLS - x);
        break;
    }
    vt.x = CLAMP(vt.x, 0, COLS - 1);
    vt.y = CLAMP(vt.y, 0, vt.rows - 1);
}
bool tty_write(byte c) {
    if (!tty_raw() || task != vt.owner)
        return false;
    dirty = true;
    if (c == 27) {
        vt.state = 1;
        return true;
    }
    if (vt.state == 1) {
        vt.state = c == '[' ? 2 : 0;
        vt.index = 0;
        memset(vt.param, 0, sizeof vt.param);
        return true;
    }
    if (vt.state == 2) {
        if (c >= '0' && c <= '9') {
            int *p = vt.param + vt.index;
            *p = MIN(9999, *p * 10 + c - '0');
        } else if (c == ';') {
            if (vt.index < 5)
                vt.index++;
        } else if (c >= 64) {
            csi(c);
            vt.state = 0;
        }
        return true;
    }
    if (c == '\r')
        vt.x = 0;
    else if (c == '\n') {
        vt.x = 0;
        vt.y++;
        scroll();
    } else if (c == 8)
        vt.x = MAX(0, vt.x - 1);
    else if (c == 9)
        vt.x = MIN(COLS, (vt.x + 8) & ~7);
    else if (c >= 32) {
        if (vt.x == COLS) {
            vt.x = 0;
            vt.y++;
            scroll();
        }
        vt.cell[vt.y][vt.x++] = c;
    }
    return true;
}
void tty_key(int act, const char *s) {
    if (!tty_raw())
        return;
    Task *t = vt.owner;
    if (act == ENTER)
        s = "\r";
    else if (act == ESC)
        s = "\033";
    else if (act == BACK)
        s = "\177";
    else if (act >= LEFT && act <= DEL)
        s = ((const char *[]){"\033[D", "\033[C", "\033[A", "\033[B", "\033[3~"})[act - LEFT];
    else if (act == PAGE_UP)
        s = "\033[5~";
    else if (act == PAGE_DOWN)
        s = "\033[6~";
    int n = strlen(s);
    if (!n || t->ninput + n > (int)sizeof t->input)
        return;
    memcpy(t->input + t->ninput, s, n);
    t->ninput += n;
    if (t->state == TASK_INPUT)
        t->state = TASK_RETRY;
}
void tty_draw(int x, int y, int w) {
    int cw = string_width(MONO, "M");
    for (int j = 0; j < vt.rows; j++)
        cut(x, y + j * 25, w, MONO, 0xe6edf9, vt.cell[j]);
    box(x + MIN(vt.x, COLS - 1) * cw, y + vt.y * 25 - 16, 2, 20, 0x83eacc);
}
