#include "desktop/apps.h"

#include "abi/abi.h"
#include "ports.inc"

const struct port catalog[14] = {
    {"temp", "Temperature", "Celsius to Fahrenheit", "Celsius|Fahrenheit|x 9 * 5 / 32 +", 0xd75745},
    {"distance", "Distance", "Kilometres to miles", "Kilometres|Miles|x 100000 * 160934 /",
     0x157dc7},
    {"split", "Split a bill", "Share a total across a group", "Total|People|Per person|x y /",
     0x7652c9},
    {"price", "Sale price", "Apply a discount to any price",
     "Price|Discount (%)|You pay|100 y - x * 100 /", 0x008877},
    {"tasks", "Tasks", "Markdown checklist", app_tasks, 0x3171d6},
    {"palette", "Color studio", "Mix RGB colors", app_palette, 0xa14cb6},
    {"words", "Word count", "Document statistics", app_words, 0x087e74},
    {"office", "BerlyxOffice", "Manage six independent apps", app_office, 0x3167d9},
    {"kesh", "Kesh", "Drawing", app_kesh, 0x3167d9},
    {"khoon", "Khoon", "Music sequencer", app_khoon, 0x3167d9},
    {"chin", "Chin", "Spreadsheet", app_chin, 0x3167d9},
    {"nevis", "Nevis", "Word processor", app_nevis, 0x3167d9},
    {"neshoon", "Neshoon", "Presentations", app_neshoon, 0x3167d9},
    {"vizi", "Vizi", "Web design", app_vizi, 0x3167d9},

};
static int current, field, fields;
static char values[2][14], title[3][48], code[128];
int installed(int i) {
    return lookup(PORTS, catalog[i].name);
}
bool package(int i, bool remove) {
    int id = installed(i);
    fs_error = remove ? "Port is not installed" : "Port already installed";
    if (remove && i >= 7 && (running & (1u << (TASKS + i - 4)))) {
        fs_error = "Close the app before removing it";
        return false;
    }
    if (remove)
        return id >= 0 && erase(id);
    return id < 0 && create(PORTS, catalog[i].name, PACKAGE, catalog[i].program) >= 0;
}
static bool decimal(const char *s, int64_t *result) {
    bool neg = *s == '-';
    if (neg)
        s++;
    if (!*s)
        return false;
    int64_t n = 0;
    int scale = 0;
    for (; *s; s++) {
        if (*s == '.' && !scale) {
            scale = 1;
            continue;
        }
        if (*s < '0' || *s > '9' || scale > 100 || n > 1000000000LL)
            return false;
        n = n * 10 + (*s - '0');
        if (scale)
            scale *= 10;
    }
    *result = (neg ? -n : n) * 1000 / MAX(scale, 1);
    return true;
}
static const char *evaluate(void) {
    int64_t stack[8];
    int sp = 0;
    for (const char *p = code; *p;) {
        if (*p == ' ') {
            p++;
            continue;
        }
        if (*p == 'x' || *p == 'y' || (*p >= '0' && *p <= '9')) {
            if (sp == LEN(stack))
                return "Overflow";
            if (*p == 'x' || *p == 'y') {
                if (!decimal(values[*p++ - 'x'], stack + sp))
                    return "Enter a number";
            } else {
                stack[sp] = (int64_t)number(p) * 1000;
                while (*p >= '0' && *p <= '9')
                    p++;
            }
            sp++;
        } else {
            if (sp < 2)
                return "Invalid port";
            int64_t b = stack[--sp], a = stack[--sp], v = 0;
            switch (*p++) {
            case '+':
                v = a + b;
                break;
            case '-':
                v = a - b;
                break;
            case '*':
                if (__builtin_mul_overflow(a, b, &v))
                    return "Overflow";
                v /= 1000;
                break;
            case '/':
                if (!b)
                    return "Cannot divide by zero";
                v = a * 1000 / b;
                break;
            default:
                return "Invalid port";
            }
            if (v > 10000000000000LL || v < -10000000000000LL)
                return "Overflow";
            stack[sp++] = v;
        }
    }
    if (sp != 1)
        return "Invalid port";
    int64_t v = stack[0] < 0 ? -stack[0] : stack[0];
    if (v > 2000000000000LL)
        return "Overflow";
    return fmt("%s%d.%03d", stack[0] < 0 ? "-" : "", (int)(v / 1000), (int)(v % 1000));
}
void run_port(int i) {
    int id = installed(i);
    if (id < 0 || nodes[id].kind != PACKAGE || !eq(files[id], catalog[i].program)) {
        notice("Install this port from the store");
        return;
    }
    if (i >= 4) {
        gui_start(path(id));
        return;
    }
    const char *s = files[id];
    fields = 0;
    while (*s) {
        const char *end = s;
        while (*end && *end != '|')
            end++;
        if (!*end) {
            copy(code, s);
            break;
        }
        if (fields == 3 || end - s >= 48)
            return;
        strcopy(title[fields++], s, end - s + 1);
        s = end + 1;
    }
    fields--;
    current = i;
    field = 0;
    memset(values, 0, sizeof(values));
    open_app(PORT);
}
void port_key(int action, const char *s) {
    if (action == ENTER || *s == '\t')
        field = (field + 1) % fields;
    else if (action == BACK)
        backspace(values[field]);
    else if ((*s >= '0' && *s <= '9') || *s == '-' || *s == '.')
        add(values[field], s);
}
void port_draw(int x, int y, int w, int h) {
    (void)h;
    center(x + w / 2, y + 55, TITLE, ink, catalog[current].title);
    for (int j = 0; j < fields; j++) {
        int a = x + w / 2 - 300, b = y + 104 + j * 70;
        label(a, b + 26, BODY, muted, title[j]);
        ui_entry(a + 236, b, 364, values[j], "0", PORT_FIELD + j, field == j);
    }
    roundbox(x + w / 2 - 300, y + 260, 600, 92, 16, tint);
    label(x + w / 2 - 280, y + 315, BODY, ink, title[fields]);
    label(x + w / 2 - 60, y + 315, TITLE, ink, evaluate());
    button(x + w / 2 - 90, y + 392, 180, tr("Back to store", "بازگشت به فروشگاه"), STORE, false);
}
void port_focus(int i) {
    if (i < fields)
        field = i;
}
