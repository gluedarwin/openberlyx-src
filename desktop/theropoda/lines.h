// SPDX-License-Identifier: MPL-2.0
// C adaptation of find_line_comment / toggle_line_comments, Helix contributors.
// Upstream helix-core/src/comment.rs, ffcec2edeb996a0169ca50e5d3e707cf1a1fb4b4.
// Work on a contiguous UTF-8 buffer with a single selected line range.
static int next_line(const char *s, int i) {
    while (s[i] && s[i] != '\n')
        i++;
    return i + (s[i] == '\n');
}
static int first_code(const char *s, int i) {
    while (s[i] == ' ' || s[i] == '\t')
        i++;
    return i;
}
static bool change_lines(int mode, const char *s, int a, int end, const char *token, char *out,
                         int capacity, int *length) {
    int column = capacity, margin = 1, t = strlen(token);
    bool commented = true;
    for (int i = a; i < end; i = next_line(s, i)) {
        int k = first_code(s, i);
        if (!s[k] || s[k] == '\n')
            continue;
        column = MIN(column, k - i);
        if (strncmp(s + k, token, t))
            commented = false;
        else if (s[k + t] != ' ')
            margin = 0;
    }
    int n = 0;
    for (int i = a; i < end;) {
        int j = next_line(s, i), k = first_code(s, i), pos = i, skip = 0;
        const char *prefix = "";
        if (mode == EDIT_INDENT)
            prefix = "    ";
        else if (mode == EDIT_OUTDENT) {
            while (skip < 4 && s[i + skip] == ' ')
                skip++;
            if (!skip && s[i] == '\t')
                skip = 1;
        } else if (s[k] && s[k] != '\n') {
            if (commented) {
                pos = k;
                skip = t + margin;
            } else {
                pos = i + column;
                prefix = token;
            }
        }
        int add_space = mode == EDIT_COMMENT && *prefix;
        int count = strlen(prefix);
        if (n + j - i - skip + count + add_space >= capacity)
            return false;
        memcpy(out + n, s + i, pos - i);
        n += pos - i;
        memcpy(out + n, prefix, count);
        n += count;
        if (add_space)
            out[n++] = ' ';
        memcpy(out + n, s + pos + skip, j - pos - skip);
        n += j - pos - skip;
        i = j;
    }
    *length = n;
    return true;
}
