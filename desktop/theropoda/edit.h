// SPDX-License-Identifier: GPL-2.0-or-later
// Mousepad's mousepad_view_duplicate adapted to the OB editor buffer.
// See docs/NOTICES.md for the source revision and license.
#include "lines.h"
static char work[SIZE];
static struct snapshot {
    char text[SIZE];
    int caret, mark;
} history[16];
static int head, count, redone;
static void record_edit(void) {
    struct snapshot *p = history + head;
    copy(p->text, content);
    p->caret = position;
    p->mark = anchor;
    head = (head + 1) % LEN(history);
    count = MIN(count + 1, LEN(history));
    redone = 0;
}
static void undo_edit(bool redo) {
    if (redo ? !redone : !count)
        return;
    if (!redo)
        head = (head + LEN(history) - 1) % LEN(history);
    struct snapshot *p = history + head;
    copy(work, p->text);
    copy(p->text, content);
    copy(content, work);
    int c = p->caret, m = p->mark;
    p->caret = position;
    p->mark = anchor;
    position = c;
    anchor = m;
    if (redo)
        head = (head + 1) % LEN(history);
    count += redo ? 1 : -1;
    redone += redo ? -1 : 1;
    modified = edit_id < 0 ? !!*content : !eq(content, files[edit_id]);
    follow = reflow = dirty = true;
}
static int line_start(int at) {
    while (at && content[at - 1] != '\n')
        at--;
    return at;
}
static const char *comment_token(void) {
    const char *ext = "";
    for (const char *p = document_name(); *p; p++)
        if (*p == '.')
            ext = p + 1;
    if (eq(ext, "lua") || eq(ext, "sql"))
        return "--";
    if (eq(ext, "py") || eq(ext, "sh") || eq(ext, "rb") || eq(ext, "toml") || eq(ext, "yaml") ||
        eq(ext, "yml") || eq(document_name(), "Makefile"))
        return "#";
    return "//";
}
static void duplicate(void) {
    int start = MIN(position, anchor), end = MAX(position, anchor);
    bool insert_eol = false;
    if (start == end) {
        start = line_start(start);
        end = next_line(content, end);
        insert_eol = start == end || content[end - 1] != '\n';
    }
    int len = strlen(content), n = end - start + insert_eol;
    if (len + n >= SIZE) {
        notice("Document full");
        return;
    }
    record_edit();
    memmove(content + end + n, content + end, len - end + 1);
    if (insert_eol)
        content[end] = '\n';
    memcpy(content + end + insert_eol, content + start, end - start);
    position += n;
    anchor += n;
    modified = follow = reflow = dirty = true;
}
static void code_action(int mode) {
    if (mode == EDIT_DUPLICATE) {
        duplicate();
        return;
    }
    if (mode == EDIT_UNDO || mode == EDIT_REDO) {
        undo_edit(mode == EDIT_REDO);
        return;
    }
    int a = line_start(MIN(position, anchor)), b = MAX(position, anchor);
    if (position == anchor || b == 0 || content[b - 1] != '\n')
        b = next_line(content, b);
    int n = 0, len = strlen(content);
    if (!change_lines(mode, content, a, b, comment_token(), work, SIZE - (len - (b - a)), &n)) {
        notice("Document full");
        return;
    }
    if (n == b - a && !memcmp(work, content + a, n))
        return;
    record_edit();
    memmove(content + a + n, content + b, len - b + 1);
    memcpy(content + a, work, n);
    if (anchor == position)
        anchor = position = CLAMP(position + n - (b - a), a, a + n);
    else {
        anchor = a;
        position = a + n;
    }
    modified = follow = reflow = dirty = true;
}
