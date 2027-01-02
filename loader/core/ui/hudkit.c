/* Based on ReJet (https://github.com/Rossybergg/ReJet). HUD and menu designs by the ReJet project.
 * This code is GPL-3.0 with additional terms (LICENSE-ADDITIONAL-TERMS.md): keep this notice. ReJet's artwork,
 * and its designs recreated other than through this code, are not open source (ASSETS-LICENSE.md). */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* The pure parts of the Velocity HUD (see hudkit.h; drawn by menu.c, docs/HUD.md). */
#include "ui/hud.h"
#include "ui/hudkit.h"

int hudkit_trick_ascii(const unsigned char *s, char *out, int cap)
{
    int n = 0;
    if (!s || !out || cap < 1)
        return 0;
    while (*s) {
        char c;
        if (*s >= 0x20 && *s < 0x7F) /* plain ASCII */
            c = (char)*s++;
        else if (s[0] == 0x82 && s[1] >= 0x60 && s[1] <= 0x79) /* full-width A..Z */
            c = (char)('A' + s[1] - 0x60), s += 2;
        else if (s[0] == 0x82 && s[1] >= 0x81 && s[1] <= 0x9A) /* full-width a..z */
            c = (char)('a' + s[1] - 0x81), s += 2;
        else if (s[0] == 0x82 && s[1] >= 0x4F && s[1] <= 0x58) /* full-width 0..9 */
            c = (char)('0' + s[1] - 0x4F), s += 2;
        else if (s[0] == 0x81 && s[1] == 0x40) /* full-width space */
            c = ' ', s += 2;
        else {
            out[0] = 0;
            return 0;
        }
        if (n + 1 >= cap) {
            out[0] = 0;
            return 0;
        }
        out[n++] = c;
    }
    out[n] = 0;
    return n > 0;
}

int hudkit_stage_from_path(const char *path)
{
    const char *name = path, *p;
    if (!path)
        return -1;
    for (p = path; *p; p++)
        if (*p == '\\' || *p == '/')
            name = p + 1;
    if ((name[0] | 0x20) != 's' || (name[1] | 0x20) != 't' || (name[2] | 0x20) != 'g' || name[3] < '0' ||
        name[3] > '9' || name[4] < '0' || name[4] > '9' || name[5] != '_')
        return -1;
    return (name[3] - '0') * 10 + (name[4] - '0');
}

/* The Japanese signs the English text uses too, after their first byte (0x81): the curly quotes around a button's name in
 * the lessons, the wide space and the dots. 0 for any other. */
static int wide_sign(unsigned char second)
{
    switch (second) {
    case 0x40: return ' ';
    case 0x63: return '.'; /* three of them */
    case 0x67: case 0x68: return '"';
    default: return 0;
    }
}

int hudkit_message_text(const unsigned char *s, char *out, int cap)
{
    int n = 0, space = 0;
    if (!s || !out || cap < 1)
        return 0;
    out[0] = 0;
    while (*s) {
        unsigned char c = *s++;
        if (c == '$' && *s) {
            unsigned char code = *s++;
            if (code == 'x' || code == 'y')
                while (*s >= '0' && *s <= '9')
                    s++;
            else if (code == 'c' && *s >= '0' && *s <= '9')
                s++;
            if (code == 'n')
                space = 1;
            continue;
        }
        if (c == 0x81 && !*s) /* its second half isn't typed yet */
            break;
        if (c == 0x81 && wide_sign(*s)) {
            const int dots = *s == 0x63;
            c = (unsigned char)wide_sign(*s++);
            if (dots) {
                if (n + (space && n > 0) + 3 >= cap)
                    return out[0] = 0, 0;
                if (space && n > 0)
                    out[n++] = ' ';
                space = 0;
                out[n++] = '.', out[n++] = '.';
            }
        }
        if (c >= 0x7F && c < 0xA0)
            return out[0] = 0, 0;
        if (c < 0x20 || c == ' ') {
            space = 1;
            continue;
        }
        if (n + (space && n > 0) + 1 >= cap)
            return out[0] = 0, 0;
        if (space && n > 0)
            out[n++] = ' ';
        space = 0;
        out[n++] = (char)c;
    }
    out[n] = 0;
    return n > 0;
}

enum { WIDE_DOTS = 0x100 }; /* call_letter: three full stops */

/* The next letter of marked-up text: 0 at its end, -1 for Japanese. Follows the colour. */
static int call_letter(const unsigned char **at, int *mark)
{
    const unsigned char *s = *at;
    int c = 0;
    while (*s && !c) {
        if (*s != '$' || !s[1]) {
            c = *s++;
            if (c == 0x81 && !*s) { /* its second half isn't typed yet */
                c = 0;
                break;
            }
            if (c == 0x81 && wide_sign(*s))
                c = *s == 0x63 ? WIDE_DOTS : wide_sign(*s), s++;
            else if (c >= 0x7F && c < 0xA0)
                c = -1;
            else if (c < 0x20)
                c = ' ';
            continue;
        }
        s += 2;
        switch (s[-1]) {
        case 'n': c = '\n'; break;
        case 'c':
            *mark = *s != '1';
            if (*s >= '0' && *s <= '9')
                s++;
            break;
        case 'x': case 'y': case 'f': case 'm': case 'h': case 'o':
            while (*s >= '0' && *s <= '9')
                s++;
            break;
        default: break;
        }
    }
    *at = s;
    return c;
}

/* All of it into text and marked (either may be NULL to only count): how many letters, or -1. */
static int call_letters(const unsigned char *s, char *text, unsigned char *marked, int cap)
{
    int n = 0, gap = 0, mark = 0, c;
    while ((c = call_letter(&s, &mark)) > 0) {
        if (c == ' ' || c == '\n') {
            gap = c == '\n' || gap == '\n' ? '\n' : ' ';
            continue;
        }
        if (n + 4 >= cap)
            return -1;
        if (gap && n) {
            if (text)
                text[n] = (char)gap, marked[n] = (unsigned char)mark;
            n++;
        }
        if (text) { /* a full stop goes with the words before it */
            text[n] = (char)(c == WIDE_DOTS ? '.' : c);
            marked[n] = (unsigned char)(mark || (!gap && n && marked[n - 1] && strchr(".,!?", text[n])));
        }
        gap = 0;
        n++;
        for (int i = 0; c == WIDE_DOTS && i < 2; i++, n++)
            if (text)
                text[n] = '.', marked[n] = marked[n - 1];
    }
    if (text)
        text[n] = 0;
    return c < 0 ? -1 : n;
}

int hudkit_call_text(const unsigned char *page, const unsigned char *typed, char *text, unsigned char *marked, int cap, int *shown)
{
    int n;
    *shown = 0;
    if (cap < 1)
        return 0;
    n = page ? call_letters(page, text, marked, cap) : 0;
    if (n <= 0) {
        text[0] = 0;
        return 0;
    }
    *shown = typed ? call_letters(typed, NULL, NULL, cap) : 0;
    *shown = *shown < 0 ? 0 : *shown > n ? n : *shown;
    return n;
}

void hudkit_call_lines(char *text, const unsigned char *marked, int one_line)
{
    int breaks = 0, at = -1, n = (int)strlen(text), best = -1;
    for (int i = 0; i < n; i++)
        if (text[i] == '\n')
            breaks++, at = i;
    if (!breaks || (breaks == 1 && (!one_line || (at > 0 && marked[at - 1] != marked[at + 1]))))
        return;
    for (int i = 0; i < n; i++) {
        if (text[i] == '\n')
            text[i] = ' ';
        if (text[i] == ' ' && (best < 0 || abs(2 * i - n) < abs(2 * best - n)))
            best = i;
    }
    if (!one_line && best > 0)
        text[best] = '\n';
}

int hudkit_match_text(const char *raw, const char *made, char *out, int cap)
{
    const char *p = strstr(raw, "$p");
    int n = 0, before = 0, after = 0, len = (int)strlen(made);
    if (!p)
        p = strstr(raw, "$P");
    if (p) { /* the name is what's left of the game's own text without what comes before and after it */
        for (const char *s = raw; *s; s++) {
            if (*s == '$' && s[1])
                s++;
            else if (s < p)
                before++;
            else
                after++;
        }
        if (before + after > len)
            return 0;
    }
    for (const char *s = raw; *s; s++) {
        if (s == p) {
            for (int i = before; i < len - after; i++) {
                if (n + 1 >= cap)
                    return 0;
                out[n++] = made[i];
            }
            s++;
            continue;
        }
        if (n + 1 >= cap)
            return 0;
        out[n++] = *s;
    }
    out[n] = 0;
    n = 0;
    for (const char *s = out; *s; s++) { /* without its marks it has to be the game's own */
        if (*s == '$' && s[1])
            s++;
        else if (*s != made[n++])
            return 0;
    }
    return n > 0 && !made[n];
}

int hudkit_joined(const char *text, char *name, int name_cap, char *rest, int rest_cap)
{
    const char *open = strchr(text, '"'), *close = open ? strchr(open + 1, '"') : NULL;
    int n = 0;
    if (!close || close == open + 1 || close - open - 1 >= name_cap || open - text > 8) /* 8: "Ora, " and the like */
        return 0;
    for (const char *p = open + 1; p < close; p++) {
        const char c = *p >= 'a' && *p <= 'z' ? (char)(*p - 'a' + 'A') : *p;
        if ((c < 'A' || c > 'Z') && c != '-')
            return 0;
        name[n++] = c;
    }
    name[n] = 0;
    n = 0;
    for (const char *p = close + 1; *p && n < rest_cap - 1; p++)
        if ((*p != ' ' && *p != '\n') || (n && rest[n - 1] != ' '))
            rest[n++] = *p == '\n' ? ' ' : *p;
    while (n && rest[n - 1] == ' ')
        n--;
    rest[n] = 0;
    return n > 0;
}

void hudkit_talk_wrap(char *text, float most, float (*wide)(const char *s, int n))
{
    for (;;) {
        int lines = 1, long_at = -1, long_n = 0, cut = -1;
        for (const char *s = text;;) {
            const int n = (int)strcspn(s, "\n");
            if (long_at < 0 && wide(s, n) > most)
                long_at = (int)(s - text), long_n = n;
            if (!s[n])
                break;
            s += n + 1;
            lines++;
        }
        if (long_at < 0 || lines >= 3)
            return;
        for (int i = long_at + 1; i < long_at + long_n - 1; i++)
            if (text[i] == ' ' && (cut < 0 || abs(2 * (i - long_at) - long_n) < abs(2 * (cut - long_at) - long_n)))
                cut = i;
        if (cut < 0)
            return;
        text[cut] = '\n';
    }
}

int hudkit_talk_name(const char *name, char *out, int cap)
{
    int n = 0;
    for (; *name; name++) {
        const char c = *name >= 'a' && *name <= 'z' ? (char)(*name - 32) : *name;
        if (n >= cap - 1 || !((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '.' || c == '\''))
            return 0;
        out[n++] = c;
    }
    out[n] = 0;
    return n > 0;
}

const char *hudkit_caller(int picture)
{
    switch (picture) { /* 23, 27, 28, 31, 33, 36 and 37 are the game's own placeholders: a number on white */
    case 0: return "BEAT";
    case 1: case 25: return "GUM";
    case 2: case 26: return "CORN";
    case 3: return "COMBO";
    case 4: return "BOOGIE";
    case 5: return "GARAM";
    case 6: return "RHYTH";
    case 7: return "CUBE";
    case 8: case 32: return "YO-YO";
    case 9: return "SODA";
    case 10: return "CLUTCH";
    case 11: return "JAZZ";
    case 12: return "POISON JAM";
    case 13: return "RAPID 99";
    case 14: return "IMMORTALS";
    case 15: return "NOISE TANKS";
    case 16: return "DOOM RIDERS";
    case 17: return "LOVE SHOCKERS";
    case 18: return "POTS";
    case 19: return "DJ PROFESSOR K";
    case 20: case 21: case 22: case 38: return "ROKKAKU POLICE";
    case 24: return "HAYASHI";
    case 29: return "ROKKAKU OFFICER";
    case 30: return "ROKKAKU COMMANDER";
    case 34: return "ZERO BEAT";
    case 35: return "ROBOY";
    case 39: return "NT-3000";
    case 40: return "GOUJI ROKKAKU";
    case 41: return "A.KU.MU";
    case 42: return "GOLDEN RHINOS";
    default: return NULL;
    }
}

int hudkit_mission_from_path(const char *path)
{
    const char *name = path, *p;
    int n = 0;
    if (!path)
        return -1;
    for (p = path; *p; p++)
        if (*p == '\\' || *p == '/')
            name = p + 1;
    if ((name[0] | 0x20) != 'm' || (name[1] | 0x20) != 's' || (name[2] | 0x20) != 's' || (name[3] | 0x20) != 'n')
        return -1;
    for (p = name + 4; p < name + 8; p++) {
        if (*p < '0' || *p > '9')
            return -1;
        n = n * 10 + (*p - '0');
    }
    return *p == '.' ? n : -1;
}

/* Stage numbers to area names, confirmed in play (docs/HUD.md). */
static const struct { int stage; const char *name; } AREAS[] = {
    {0, "GARAGE"},
    {10, "SHIBUYA TERMINAL"},
    {11, "CHUO STREET"},
    {12, "DOGENZAKA HILL"},
    {13, "HIKAGE STREET"},
    {20, "ROKKAKU-DAI HEIGHTS"},
    {21, "TOKYO UNDERGROUND SEWAGE FACILITY"},
    {22, "KIBOGAOKA HILL"},
    {23, "BOTTOM OF THE SEWAGE FACILITY"},
    {24, "FORTIFIED RESIDENTIAL ZONE"},
    {30, "99TH STREET"},
    {31, "SKY DINOSAURIAN SQUARE"},
    {32, "FUTURE SITE OF ROKKAKU EXPO STADIUM"},
    {33, "HIGHWAY ZERO"},
    {34, "SKYSCRAPER DISTRICT AND PHARAOH PARK"},
    {50, "SHOWA PARK"},
    {51, "RADEN PARK"},
    {52, "TSUZURA PARK"},
}; /* not named: 08, a set used only for a cutscene (the DJ's) */

const char *hudkit_area_name(int stage)
{
    for (unsigned i = 0; i < sizeof AREAS / sizeof AREAS[0]; i++)
        if (AREAS[i].stage == stage)
            return AREAS[i].name;
    return 0;
}

void hudkit_group_digits(long n, int language, char *out, int cap)
{
    char digits[24], sep = language == 2 ? ' ' : language >= 3 && language <= 5 ? '.' : ',';
    int nd = 0, o = 0;
    unsigned long u = n < 0 ? 0UL - (unsigned long)n : (unsigned long)n;
    if (!out || cap < 1)
        return;
    do {
        digits[nd++] = (char)('0' + u % 10);
        u /= 10;
    } while (u && nd < (int)sizeof digits);
    if (n < 0 && o + 1 < cap)
        out[o++] = '-';
    for (int i = nd - 1; i >= 0; i--) {
        if (o + 1 >= cap)
            break;
        out[o++] = digits[i];
        if (i > 0 && i % 3 == 0 && o + 1 < cap)
            out[o++] = sep;
    }
    out[o] = 0;
}

int hudkit_boost_arrows(int cap)
{
    int n = cap / 10;
    return n < 1 ? 1 : n > 6 ? 6 : n;
}

float hudkit_arrow_fill(int cans, int arrow)
{
    float f = (float)(cans - 10 * arrow) / 10.0f;
    return f < 0 ? 0 : f > 1 ? 1 : f;
}

void hudkit_trail_init(HudTrail *t)
{
    t->trail = 0;
    t->last = -1;
    t->hold = 0;
    t->flash = 0;
}

#define TRAIL_HOLD 0.35f  /* seconds the lost part stays before it drains */
#define TRAIL_DRAIN 0.9f  /* of the bar per second */
#define FLASH_TIME 0.2f

void hudkit_trail_update(HudTrail *t, float health, float dt)
{
    if (dt < 0)
        dt = 0;
    if (t->last < 0) { /* the first value: nothing to trail */
        t->trail = t->last = health;
        return;
    }
    if (health < t->last - 0.0005f) { /* a hit: the trail starts from the old health, or stays further out */
        if (t->trail < t->last)
            t->trail = t->last;
        t->hold = TRAIL_HOLD;
        t->flash = 1;
    }
    else if (health > t->trail)
        t->trail = health; /* healing: no trail */
    t->last = health;
    t->flash -= dt / FLASH_TIME;
    if (t->flash < 0)
        t->flash = 0;
    if (t->hold > 0)
        t->hold -= dt;
    else if (t->trail > health) {
        t->trail -= TRAIL_DRAIN * dt;
        if (t->trail < health)
            t->trail = health;
    }
}

int hudkit_speed_lit(float speed, int segments, float *partial)
{
    float s = (speed < 0 ? 0 : speed > 1 ? 1 : speed) * (float)segments;
    int lit = (int)s;
    if (lit >= segments) {
        lit = segments;
        s = (float)segments;
    }
    if (partial)
        *partial = s - (float)lit;
    return lit;
}

int hudkit_clip_x(const float *x, const float *y, int n, float xmax, float *ox, float *oy)
{
    int m = 0;
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n, in_i = x[i] <= xmax, in_j = x[j] <= xmax;
        if (in_i) {
            ox[m] = x[i];
            oy[m++] = y[i];
        }
        if (in_i != in_j) { /* the edge crosses the line */
            float t = (xmax - x[i]) / (x[j] - x[i]);
            ox[m] = xmax;
            oy[m++] = y[i] + (y[j] - y[i]) * t;
        }
    }
    return m >= 3 ? m : 0;
}

/* Whether the typed banner is the start of the file's string at `s` (up to `left` bytes). The game wraps a long
 * line where it reaches the banner's width: it types "$n" and the next line's position ($xNNN) where the file has a
 * space, so "$n" matches one space and position codes are skipped. A code still being typed at the end matches. */
static int banner_matches(const unsigned char *b, const unsigned char *s, unsigned long left)
{
    while (*b) {
        if (b[0] == '$' && (b[1] == 'x' || b[1] == 'y')) {
            b += 2;
            while (*b >= '0' && *b <= '9')
                b++;
            continue;
        }
        if (b[0] == '$' && b[1] == 'n') {
            unsigned long step = left >= 2 && s[0] == '$' && s[1] == 'n' ? 2 : left && *s == ' ' ? 1 : 0;
            if (!step) /* the file's own line break, or the space the game wrapped at */
                return 0;
            b += 2;
            s += step;
            left -= step;
            continue;
        }
        if (b[0] == '$' && !b[1]) /* a code still being typed */
            return 1;
        if (!left || *s != *b)
            return 0;
        b++;
        s++;
        left--;
    }
    return 1;
}

int hudkit_banner_in_file(const unsigned char *banner, const unsigned char *file, unsigned long len, int complete)
{
    unsigned long n = 0, i;
    if (!banner)
        return -1;
    while (banner[0] == '$' && (banner[1] == 'x' || banner[1] == 'y')) { /* its position: $x then digits */
        banner += 2;
        while (*banner >= '0' && *banner <= '9')
            banner++;
    }
    while (banner[n])
        n++;
    if (!n || (n < 5 && !complete))
        return -1;
    if (!file)
        return 0;
    for (i = 0; i < len; i++)
        if (file[i] == banner[0] && (i == 0 || file[i - 1] == 0) && banner_matches(banner, file + i, len - i))
            return 1;
    return 0;
}

int hudkit_tag_popup_is_area(int popup_total, int area_total)
{
    return area_total > 0 && popup_total == area_total;
}

int hudkit_tag_done(unsigned parts, unsigned bits)
{
    for (unsigned i = 0; i < parts && i * 3 < 32; i++)
        if ((bits >> (i * 3) & 7) == 7)
            return 0;
    return 1;
}

int hudkit_mission_text_file(const char *path)
{
    size_t n;
    if (hudkit_mission_from_path(path) < 0)
        return 0;
    n = strlen(path);
    return n > 4 && path[n - 4] == '.' && (path[n - 3] | 0x20) == 'b' && (path[n - 2] | 0x20) == 'i' &&
           (path[n - 1] | 0x20) == 'n';
}

const char *hudkit_area_short_name(int stage)
{
    /* only the names that ran to a third of the screen (the user, 2026-12-13) */
    static const struct { int stage; const char *name; } SHORT[] = {
        {21, "SEWAGE FACILITY"},
        {23, "SEWAGE FACILITY DEPTHS"},
        {32, "EXPO STADIUM SITE"},
        {34, "PHARAOH PARK"},
    };
    for (unsigned i = 0; i < sizeof SHORT / sizeof *SHORT; i++)
        if (SHORT[i].stage == stage)
            return SHORT[i].name;
    return hudkit_area_name(stage);
}

float hudkit_slide_away(float left, float screen_left, float width, float margin, float t)
{
    if (t <= 0)
        return 0;
    if (t > 1)
        t = 1;
    return t * (left - screen_left + width + margin);
}

int hudkit_talk_box_showing(unsigned long flags, unsigned long state)
{
    return !(flags & 0x40000000ul) && state >= 1 && state <= 7;
}

int hudkit_area_strip_shown(int stage, float race_time)
{
    return stage >= 0 && hudkit_area_name(stage) && race_time < 0;
}

int hudkit_item_slot_hidden(int state, int shown)
{
    return state != 8 && shown <= 0;
}

int hudkit_item_icon(int state, int held, int shown, int spin)
{
    if (state == 8)
        return spin >= 0 && spin <= 8 ? spin : 0;
    if (held < 0 || shown < 0 || shown > 11)
        return -1;
    return shown;
}

int hudkit_ordinal(int place)
{
    int n = place;
    if (n % 100 >= 11 && n % 100 <= 13)
        return 3;
    return n % 10 == 1 ? 0 : n % 10 == 2 ? 1 : n % 10 == 3 ? 2 : 3;
}

int hudkit_viewport_player(unsigned long x, unsigned long y, unsigned long w, unsigned long h, unsigned long sw,
                           unsigned long sh)
{
    int col = w && sw && w * 2 <= sw + 2 && x * 2 >= sw - 2 ? 1 : 0;
    int row = h && sh && h * 2 <= sh + 2 && y * 2 >= sh - 2 ? 1 : 0;
    int cols = w && sw && w * 2 <= sw + 2 ? 2 : 1;
    return row * cols + col;
}

const char *hudkit_timer_label(int mission)
{
    int kind = mission / 100;
    return kind == 30 || kind == 31 || kind == 33 ? "TIME" : "RACE";
}

int hudkit_split_viewport(unsigned long w, unsigned long h, unsigned long sw, unsigned long sh)
{
    return w < sw && w * 5 >= sw * 2 && h * 5 >= sh * 2;
}

int hudkit_combo_sum(HudComboSum *s, int tricks, int chain, unsigned long mission)
{
    if (tricks <= 0) { /* no combo: the last one's total stays, in its mission */
        s->tricks = s->chain = 0;
        if (mission != s->mission)
            s->total = 0;
        s->mission = mission;
        return s->total;
    }
    if (tricks < s->tricks || !s->tricks) /* a new combo */
        s->total = s->chain = 0;
    if (chain > s->chain)
        s->total += chain - s->chain;
    else if (chain > 0 && chain < s->chain) /* the multiplier dropped: a new chain */
        s->total += chain;
    s->chain = chain > 0 ? chain : 0;
    s->tricks = tricks;
    return s->total;
}

void hudkit_combo_update(HudCombo *c, float fade, float slide, int points, int mult, int tricks, int total,
                         double now_ms)
{
    float t;
    if (tricks > 0) {
        if (!c->tricks || tricks < c->tricks) /* a new combo */
            c->ended = c->best = 0;
        if (tricks > c->best)
            c->best = tricks;
        c->total = total;
    }
    else if (c->tricks > 0) { /* it's over */
        if (total > c->total)
            c->total = total;
        c->ended = c->best > 1 && c->total > 0;
        c->end_ms = now_ms;
    }
    c->tricks = tricks > 0 ? tricks : 0;
    if (!c->ended) {
        c->points = points;
        c->mult = mult;
        c->fade = fade;
        c->slide = slide;
        c->swap = 0;
        return;
    }
    t = (float)(now_ms - c->end_ms);
    c->swap = t < HUDKIT_COMBO_SWAP_MS ? t / HUDKIT_COMBO_SWAP_MS : 1;
    c->fade = t <= HUDKIT_COMBO_HOLD_MS ? 1 : 1 - (t - HUDKIT_COMBO_HOLD_MS) / HUDKIT_COMBO_OUT_MS;
    c->slide = 1;
    if (c->fade < 0)
        c->fade = 0;
}

int hudkit_tags_current(unsigned long walk_frame, unsigned long stage_frame)
{
    return (long)(walk_frame - stage_frame) >= 0;
}

int hudkit_player_count(int split, int slots_seen, int trees)
{
    return split && trees > slots_seen ? trees : slots_seen;
}

int hudkit_hud_slot(int split, unsigned long x, unsigned long y, unsigned long w, unsigned long h, unsigned long sw,
                    unsigned long sh, int shared)
{
    if (split && w >= sw && h >= sh)
        return shared;
    return hudkit_viewport_player(x, y, w, h, sw, sh);
}

int hudkit_item_from_stat(int held, unsigned long since, int *spinning)
{
    *spinning = 0;
    if (held <= 0 || held > 8)
        return -1;
    if (since < 180) {
        *spinning = 1;
        return (int)(since / 6 % 9);
    }
    return held;
}

float hudkit_marquee(float text_w, float box_w, float speed, double ms)
{
    double travel = text_w - box_w, move, cycle, t;
    if (travel <= 0 || speed <= 0 || ms <= 0)
        return 0;
    move = travel / speed * 1000.0;
    cycle = 2 * (HUDKIT_MARQUEE_WAIT + move); /* wait, forward, wait, back */
    t = ms - (double)(long long)(ms / cycle) * cycle; /* fmod without the CRT's */
    if (t <= HUDKIT_MARQUEE_WAIT) /* at the start */
        return 0;
    t -= HUDKIT_MARQUEE_WAIT;
    if (t < move) /* forward */
        return (float)(t / 1000.0 * speed);
    t -= move;
    if (t <= HUDKIT_MARQUEE_WAIT) /* at the end */
        return (float)travel;
    t -= HUDKIT_MARQUEE_WAIT; /* back */
    return (float)(travel - t / 1000.0 * speed);
}

const char *hudkit_path_cut(const char *path, size_t from)
{
    size_t len = strlen(path);
    if (from >= len)
        return path + len;
    for (size_t i = from; i < len; i++)
        if (path[i] == '\\' || path[i] == '/')
            return path + i;
    return path + from;
}

void hudkit_help_line(char *out, size_t size, const char *help, int restart)
{
    if (!size)
        return;
    if (!help || !help[0])
        snprintf(out, size, "%s", restart ? HUDKIT_RESTART_NOTE : "");
    else
        snprintf(out, size, restart ? "%s   " HUDKIT_RESTART_NOTE : "%s", help);
}

const char *hudkit_test_name(int test)
{
    static const char *const names[HUDTEST_COUNT] = {"Off",       "Boost ready", "Health",     "Area name",
                                                     "Objective", "Call",        "Items",      "Combo",
                                                     "Soul",      "Area done",   "Race",       "Someone joins"};
    return test >= 0 && test < HUDTEST_COUNT ? names[test] : "Off";
}

void hudkit_test_state(struct HudValues *v, int test, float t)
{
    float phase;
    if (test <= HUDTEST_OFF || test >= HUDTEST_COUNT)
        return;
    phase = t - HUDTEST_LOOP * (float)(int)(t / HUDTEST_LOOP); /* 0..HUDTEST_LOOP */
    v->show_health = v->show_cans = v->show_speed = 1;
    if (v->health_max <= 0)
        v->health = v->health_max = 1;
    if (v->cans_max <= 0)
        v->cans_max = 30;
    switch (test) {
    case HUDTEST_BOOST:
        v->cans = 20;
        v->item = 0;
        break;
    case HUDTEST_HEALTH:
        v->health = v->health_max * (phase < 4 ? 1 - phase / 4 : (phase - 4) / 2);
        break;
    case HUDTEST_AREA:
        v->stage = 12;
        v->stage_age = phase;
        break;
    case HUDTEST_OBJECTIVE:
        v->stage = 12;
        v->stage_age = 10;
        snprintf(v->objective, sizeof v->objective, "%.*s", (int)(phase * 30), "Spray over every tag on the overpass.");
        v->objective_age = phase;
        break;
    case HUDTEST_CALL:
        v->stage = 12;
        v->stage_age = 10;
        snprintf(v->objective, sizeof v->objective, "Spray over every tag on the overpass.");
        v->objective_age = 10;
        v->talking = phase >= 1 && phase < 4;
        break;
    case HUDTEST_ITEMS:
        v->item = 2 + (int)(t / 2) % 7; /* 2..8: item 1 hasn't been seen in play */
        v->item_spinning = 0;
        v->item_fade = 1;
        break;
    case HUDTEST_COMBO:
        snprintf(v->trick, sizeof v->trick, "Test Grind");
        v->trick_fade = 1;
        v->trick_slide = phase < 0.3f ? phase / 0.3f : 1;
        v->trick_points = 1250;
        v->trick_mult = 4;
        v->trick_total = 5000;
        v->combo_tricks = phase < 3 ? 6 : 0;
        v->combo_fade = phase < 3 ? 1.0f : 0.0f;
        v->combo_slide = phase < 0.3f ? phase / 0.3f : 1;
        v->combo_total_fade = phase >= 3 ? 1.0f : 0.0f;
        v->tricks = 6;
        v->tricks_fade = 1;
        v->tricks_slide = 1;
        v->score = 123450;
        break;
    case HUDTEST_SOUL:
        v->soul = 7;
        v->soul_fade = phase < 3 ? 1 : phase < 4 ? 4 - phase : 0;
        break;
    case HUDTEST_TAGS:
        v->tags_total = 20;
        v->tags_done = phase < 2 ? 19 : 20;
        v->tag_fade = phase >= 2 && phase < 4 ? 1.0f : 0.0f;
        break;
    case HUDTEST_RACE:
        v->race_time = 90 - t;
        if (v->race_time < 0)
            v->race_time = 0;
        v->race_mode = 0;
        v->race_place = 1 + (int)(t / 3) % 4;
        v->race_lap = 1 + (int)(t / HUDTEST_LOOP) % 3;
        v->race_laps = 3;
        break;
    }
}

int hudkit_list_first(int sel, int n, int vis, int first)
{
    if (vis <= 0 || n <= vis)
        return 0;
    if (sel < first)
        first = sel;
    if (sel >= first + vis)
        first = sel - vis + 1;
    if (first > n - vis)
        first = n - vis;
    return first < 0 ? 0 : first;
}

int hudkit_style(int style, int split)
{
    return split && style == 1 ? 0 : style;
}

void hudkit_arrow_point(float x, float y, float z, int turn, float out[2])
{
    const float a = (float)(turn & 0xFFFF) * (6.2831853f / 65536), c = cosf(a), s = sinf(a);
    const float X = x * c - z * s, Z = x * s + z * c;
    const float up = y * 0.743f - Z * 0.669f, near_ = y * 0.669f + Z * 0.743f; /* from 42 degrees above */
    const float k = 4.2f / (4.2f - 0.9f * near_);
    out[0] = X * k;
    out[1] = -up * k;
}
