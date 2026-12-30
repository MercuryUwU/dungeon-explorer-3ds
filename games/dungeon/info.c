// Dungeon Explorer - the pages of the bottom screen, and what is on screen (for START = skip a story scene).
// The game runs on the sub CPU: everything is read from its program RAM. One thing is written: the flag with which the
// opening ends by itself, so that START leaves it at once (the game has no button for that).
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "md.h"
#include "ui.h"
#include "rpg.h"
#include "way.h"

static unsigned r8(unsigned a) { return C.prg[a & 0x7FFFF]; }
static unsigned r16(unsigned a) { return r8(a) << 8 | r8(a + 1); }
static unsigned r32(unsigned a) { return r16(a) << 16 | r16(a + 2); }

// ---------------------------------------------------------------- story scenes
// The game has four tasks; $6D3A holds where each goes on in the next frame. The opening and the ending are modules at $54000.
int info_talk(void) {
    int opening = r32(0x54000) == 0x11FC0001 && r32(0x54040) == 0x41FA00B0, ending = r32(0x54000) == 0x454E4420;
    if (!opening && !ending) return TALK_NONE;
    for (unsigned t = 0; t < 16; t += 4) {
        unsigned pc = r32(0x6D3A + t);
        if (!(r8(0x6D1A + t) & 0x80) || pc < 0x54000 || pc >= 0x56000) continue;
        if (opening) {
            if (pc != 0x540C4) continue;                           // the scrolling text
            if (g_skipping) C.prg[0x54130] |= 0x80;                // "the text is over"
            return TALK_SCENE;
        }
        if (pc == 0x54134) return TALK_CHOICE;                     // the wish
        if (pc == 0x54212) return TALK_NONE;                       // "the end": START goes to the title
        return TALK_SCENE;
    }
    return TALK_NONE;
}

// ---------------------------------------------------------------- the copy the pages are drawn from
#define MAXBLK 0x2000                                              // the game's own limit for a map
typedef struct { uint16_t x, y; } Dot;
static struct {
    int ok, who;                                                   // who: the player shown, 0..3
    uint8_t cls, level, keys, magic, cond, amulet, nitem, room, weapon[3], stat[4], plus[4], item[16];
    uint16_t life, lifem, food;
    uint32_t exp, gold; int32_t next;
    int nbox, nhero, nbar;
    Dot hero[4];
    struct { uint8_t kind; uint16_t hp, max; } bar[4];             // life of the enemies: 0 monster, 1 nest, 2 boss, 3 crystal
} I;
static Dot box[32];
static uint16_t face[24 * 24]; static int have_face;
static struct {
    int ok, cols, rows, shift, nblk, step, pass, calm; unsigned key; uint32_t pal;
    uint16_t map[MAXBLK];                                          // block numbers
    uint16_t pals[64]; unsigned quiet; int relit;                                  // the colours as they were when the room was quiet: many walls glow and flash
    int black; uint8_t light5[32], light6[64];                     // dark places are shown brighter than they are; black: a room without light
    uint16_t b[1024][256];                                         // each 16 x 16 block in screen colours
} M;
static int zoom, item_page;

static uint16_t col565(unsigned w) { return (uint16_t)((w >> 1 & 7) * 36 >> 3 << 11 | ((w >> 5 & 7) * 36 >> 2) << 5 | (w >> 9 & 7) * 36 >> 3); }
static int list(unsigned head, Dot *d, int max, int boxes) {       // the game's chains of moving things
    int n = 0, guard = 0;
    for (unsigned a = r32(head); a >= 0x19000 && a < 0x1A000 && n < max && guard < 200; a = r32(a + 0xB40), guard++) {
        if (!(r8(a) & 0x80)) continue;
        if (boxes && r16(a + 0x3C0) != 0x0800) continue;           // chests, keys, doors; not sparks and shots
        d[n].x = (uint16_t)r16(a + 0xDC0); d[n++].y = (uint16_t)r16(a + 0xF00);
    }
    return n;
}
// The nearest enemies and their life. A monster's life counts down at +$21C0; the most it had is remembered here.
// Bosses: most count the same way, two of them count the hits upwards, two share one count. Where it is not known none is shown.
static uint16_t most[256]; static uint32_t most_id[256];
static void read_bars(void) {
    unsigned area = r8(0x7408) & 0x7F, boss = (area >= 8 && area <= 13) || area == 15; int n = 0, dd[4], up = -1, lo = -1;
    memset(I.bar, 0, sizeof I.bar);
    for (int l = 0, guard = 0; l < 2; l++) for (unsigned o = r32(l ? 0x6DBA : 0x6DB6); o >= 0x19000 && o < 0x1A000 && guard < 400; o = r32(o + 0xB40), guard++) {     // bosses have a list of their own
        if (!(r8(o) & 0x80)) continue;
        unsigned cls = r8(o + 0x1F40), hp = r16(o + 0x21C0), kind = cls == 4 ? 0 : cls == 0x14 ? area == 7 ? 3 : 1 : 2, i = (o - 0x19000) >> 2 & 255, max = 0;
        if (cls == 0xFF || (kind == 2 && !boss)) continue;
        if (boss && l) kind = 2;
        if (kind == 2 && area == 10) { if (o == r32(0x18C1E) || o == r32(0x18C22)) { if ((int)hp > up) { lo = up; up = (int)hp; } else if ((int)hp > lo) lo = (int)hp; } continue; }
        if (kind == 2 && area == 13) continue;                     // one count for its four heads, below
        if (kind == 2 && (area == 11 || area == 15)) {             // the worm's head; the hands and the two eyes of the last one
            unsigned type = r8(o + 0x1F41);
            max = area == 11 ? r8(o + 0x1CC1) & 1 ? 150 : 0 : type == 8 || type == 10 ? 1000 : type == 14 ? 2000 : 0;
            if (hp >= max) continue;
            hp = max - hp;
        }
        if (!hp || hp > 5000) continue;
        if (!max) {
            uint32_t id = cls << 24 | r8(o + 0x1F41) << 16 | (r32(o + 0x2800) & 0xFFFF);
            if (id != most_id[i] || hp > most[i]) { most_id[i] = id; most[i] = (uint16_t)hp; }
            max = most[i];
        }
        int dx = (int)r16(o + 0xDC0) - I.hero[0].x, dy = (int)r16(o + 0xF00) - I.hero[0].y, d = kind == 2 ? -1 : dx * dx + dy * dy, k;
        if (d > 260 * 260) continue;
        if (n == 4 && d >= dd[3]) continue;
        for (k = n < 4 ? n++ : 3; k > 0 && dd[k - 1] > d; k--) { dd[k] = dd[k - 1]; I.bar[k] = I.bar[k - 1]; }
        dd[k] = d; I.bar[k].kind = (uint8_t)kind; I.bar[k].hp = (uint16_t)hp; I.bar[k].max = (uint16_t)max;
    }
    if (area == 7 && !strcmp(g_way.what, "Defeat the guardian") && r32(0x6DBA) < 0x1A000 && r32(0x6DBA) >= 0x19000 && n < 4) { int v = 3000 - (int)r16(0x18C28); if (v > 0) { I.bar[n].kind = 2; I.bar[n].hp = (uint16_t)v; I.bar[n++].max = 3000; } }    // the guardian of the gate
    if (area == 13 && r32(0x6DBA) < 0x1A000 && n < 4) { int v = 1000 - (int)r16(0x18C1A); if (v > 0) { I.bar[n].kind = 2; I.bar[n].hp = (uint16_t)v; I.bar[n++].max = 1000; } }
    if (up >= 0 && lo >= 0 && n < 4) {                             // the pair: it ends at 1250 hits on one, 500 on both, or 1000 and 250
        int a = 1250 - up, b = 500 - lo, c = 1000 - up > 250 - lo ? 1000 - up : 250 - lo; if (b < a) a = b; if (c < a) a = c;
        if (a > 0) { I.bar[n].kind = 2; I.bar[n].hp = (uint16_t)a; I.bar[n++].max = 500; }
    }
    I.nbar = n;
}
static void read_face(int who) {                                   // 3 x 3 tiles of the panel, first palette
    for (int t = 0; t < 9; t++) {
        const uint8_t *g = &V.vram[(0x700 + r8(0x15B2C + (unsigned)who * 9 + (unsigned)t)) * 32];
        for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) {
            unsigned v = g[y * 4 + (x >> 1)]; v = x & 1 ? v & 15 : v >> 4;
            face[(t / 3 * 8 + y) * 24 + t % 3 * 8 + x] = col565(V.cram[v]);
        }
    }
}
static uint16_t small[1024][144]; static uint8_t small_s[1024];     // the blocks as the map shows them, s pixels wide; made when they are needed
static int shrink(int n) {                                         // one block from its four tiles; 1 = it looks different now
    uint16_t o[256];
    for (int t = 0; t < 4; t++) {
        unsigned w = r16(0x5A000 + (unsigned)n * 8 + (unsigned)t * 2);
        const uint8_t *g = &V.vram[(w & 0x7FF) * 32]; const uint16_t *pal = &M.pals[(w >> 13 & 3) * 16];
        for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) {
            int yy = w & 0x1000 ? 7 - y : y, xx = w & 0x800 ? 7 - x : x;
            unsigned v = g[yy * 4 + (xx >> 1)]; v = xx & 1 ? v & 15 : v >> 4;
            o[((t >> 1) * 8 + y) * 16 + (t & 1) * 8 + x] = v ? col565(pal[v]) : 0;       // not the colour behind it all: that one flashes
        }
    }
    if (!memcmp(o, M.b[n], sizeof o)) return 0;
    memcpy(M.b[n], o, sizeof o); small_s[n] = 0; return 1;
}
static const uint16_t *block(int n, int s) {                       // every point of the small picture is the mean of what it covers
    uint16_t *d = small[n]; if (small_s[n] == s) return d;
    small_s[n] = (uint8_t)s;
    for (int y = 0; y < s; y++) for (int x = 0; x < s; x++) {
        unsigned R = 0, G = 0, B = 0;
        for (int v = y * 16 / s; v * s < (y + 1) * 16; v++) {
            int v0 = v * s > y * 16 ? v * s : y * 16, v1 = (v + 1) * s < (y + 1) * 16 ? (v + 1) * s : (y + 1) * 16;
            for (int u = x * 16 / s; u * s < (x + 1) * 16; u++) {
                int u0 = u * s > x * 16 ? u * s : x * 16, u1 = (u + 1) * s < (x + 1) * 16 ? (u + 1) * s : (x + 1) * 16;
                unsigned k = (unsigned)((v1 - v0) * (u1 - u0)), c = M.b[n][v * 16 + u]; R += (c >> 11) * k; G += (c >> 5 & 63) * k; B += (c & 31) * k;
            }
        }
        d[y * s + x] = (uint16_t)((R + 128) >> 8 << 11 | (G + 128) >> 8 << 5 | (B + 128) >> 8);
    }
    return d;
}
static void lighten(void) {
    unsigned sum = 0, n = 0;
    for (int r = 0; r < M.rows; r++) for (int c = 0; c < M.cols; c++) { const uint16_t *b = M.b[M.map[(r << (4 + M.shift)) + c] & 1023]; for (int k = 34; k < 256; k += 68) if (b[k]) { sum += (b[k] >> 11) * 2 + (b[k] >> 5 & 63) * 2 + (b[k] & 31); n++; } }
    M.black = n * 50 < (unsigned)(M.rows * M.cols);
    unsigned mean = n ? sum / n : 60, by = mean >= 60 ? 16 : mean < 26 ? 37 : 60 * 16 / mean;
    for (unsigned i = 0; i < 64; i++) { unsigned v = i * by / 16; M.light6[i] = (uint8_t)(v > 63 ? 63 : v); if (i < 32) M.light5[i] = (uint8_t)(v > 31 ? 31 : v); }
}
static int map_poll(void) {
    if (r8(0x745E) != 0xFF) { int was = M.ok; M.key = 0; M.ok = 0; return was; }       // the room is being loaded
    unsigned key = r32(0x7408) ^ r32(0x741A) ^ r32(0x746A) ^ r8(0x7468) << 28; int c = 0;
    if (key != M.key) {
        M.key = key; M.ok = 0; M.step = 0; M.pass = 0; M.calm = 0; M.nblk = 0;
        M.cols = (int)r16(0x746A); M.rows = (int)r16(0x746C); M.shift = (int)r8(0x7468) & 7;
        if (M.cols < 1 || M.rows < 1 || M.cols > (16 << M.shift) || (M.rows << (4 + M.shift)) > MAXBLK) { M.cols = 0; return 1; }
        return 1;
    }
    if (!M.cols) return 0;
    // doors open and walls break: a few rows are read again each time
    int from = M.ok ? M.step : 0, n = M.ok ? 4 : M.rows;
    for (int k = 0; k < n; k++) {
        int r = (from + k) % M.rows; uint16_t *d = M.map + (r << (4 + M.shift)); unsigned a = 0x5C000 + (unsigned)(r << (5 + M.shift));
        for (int x = 0; x < M.cols; x++) { uint16_t v = (uint16_t)(r16(a + (unsigned)x * 2) & 0x3FF); if (v != d[x]) { d[x] = v; c = M.ok; } if (v >= M.nblk) M.nblk = v + 1; }
    }
    M.step = (from + n) % M.rows;
    // colours: only when the picture is neither fading in nor out
    unsigned light = 0; for (int i = 0; i < 64; i++) light += (V.cram[i] >> 1 & 7) + (V.cram[i] >> 5 & 7) + (V.cram[i] >> 9 & 7);
    if (light != M.pal) { unsigned d = light > M.pal ? light - M.pal : M.pal - light; M.pal = light; if (d > 40) M.calm = 0; }
    if (light < 40) { M.calm = 0; return c; }                      // black: the level is being loaded
    if (M.calm < 6) { if (++M.calm == 6) { memcpy(M.pals, V.cram, sizeof M.pals); M.quiet = light; M.pass = 0; M.relit = 1; } return c; }
    if (light + 14 >= M.quiet && light <= M.quiet + 14) for (int i = 0; i < 64; i++) {        // a colour that comes and goes: its darkest
        unsigned a = V.cram[i], b = M.pals[i];
        if ((a >> 1 & 7) + (a >> 5 & 7) + (a >> 9 & 7) < (b >> 1 & 7) + (b >> 5 & 7) + (b >> 9 & 7)) M.pals[i] = (uint16_t)a;
    }
    for (int k = 0; k < (M.ok ? 12 : 64) && M.nblk; k++) {
        c |= shrink(M.pass++) & M.ok;
        if (M.pass >= M.nblk) { M.pass = 0; if (M.relit) { M.relit = 0; lighten(); c = 1; } if (!M.ok) { M.ok = 1; return 1; } break; }
    }
    return c;
}
int info_poll(void) {
    static uint32_t last; uint32_t h = 2166136261u; int who = -1, c = 0;
    if (r32(0xC000) == 0x47414D45 && !(r8(0x6D12) & 0x7F))         // the game's program is there, and it is not the title's demo
        for (int k = 0; k < 4 && who < 0; k++) if ((r8(0x779E + (unsigned)k * 4) & 0xE0) == 0xE0 && r16(0x780E + (unsigned)k * 4)) who = k;
    if (who < 0) { c = I.ok; I.ok = 0; M.key = 0; M.ok = 0; have_face = 0; return c; }
    unsigned p = (unsigned)who * 4;
    I.who = who; I.cls = (uint8_t)(r8(0x779F + p) >> 1); I.level = (uint8_t)r8(0x77A0 + p); I.keys = (uint8_t)r8(0x77A1 + p); I.magic = (uint8_t)r8(0x79DE + p);
    I.life = (uint16_t)r16(0x77AE + p); I.lifem = (uint16_t)r16(0x780E + p); I.food = (uint16_t)r16(0x77B0 + p);
    I.exp = r32(0x781E + p); { uint32_t t = r32(0x782E + p); I.next = t ? (int32_t)(t - I.exp) : -1; }
    I.gold = r32(0x7A5E); I.cond = (uint8_t)r8(0x7811 + p); I.amulet = (uint8_t)r8(0x7851 + p);
    for (unsigned k = 0; k < 3; k++) I.weapon[k] = (uint8_t)r8(0x784E + k + p);
    static const uint16_t st[4] = { 0x77EE, 0x77F0, 0x77FE, 0x7800 };
    for (int k = 0; k < 4; k++) { I.stat[k] = (uint8_t)r8(st[k] + p); I.plus[k] = (uint8_t)r8(st[k] + 1u + p); }
    I.nitem = (uint8_t)r8(0x7891 + p); if (I.nitem > 16) I.nitem = 16;
    I.room = (uint8_t)r8(0x79DF + p);
    for (unsigned k = 0; k < 16; k++) I.item[k] = k < I.nitem ? (uint8_t)r8(0x18B1E + (unsigned)who * 16 + k) : 0;
    memset(I.hero, 0, sizeof I.hero); I.nhero = list(0x6DAE, I.hero, 4, 0); read_bars();
    if (U.page == 0) {
        c |= way_poll(who, I.keys);
        I.nbox = list(0x6DBE, box, 32, 1);
        for (int k = 0; k < I.nbox; k++) h = (h ^ box[k].x ^ (uint32_t)box[k].y << 16) * 16777619u;
    } else I.nbox = 0;
    c |= map_poll() && U.page == 0;
    if (have_face <= 20 && M.ok && ++have_face % 10 == 1) { read_face(who); c = 1; }   // again a little later: the panel may still be on its way
    I.ok = 1;
    for (const uint8_t *q = (const uint8_t *)&I; q < (const uint8_t *)(&I + 1); q++) h = (h ^ *q) * 16777619u;
    if (h != last) { last = h; c = 1; }
    return c;
}

// ---------------------------------------------------------------- drawing
const int info_pages = 2;
const char *const info_tab[] = { "Map", "Items" };
#define WHITE RPG_WHITE
#define GREY  RPG_GREY
#define GOLD  RPG_YELLOW
static const char *const cls_name[6] = { "Knight", "Monk", "Elf", "Mage", "Beast", "Ninja" };
static void tidy(unsigned a, int n, char *out) {                   // names are stored in capitals, in two parts filled up with blanks
    int k = 0, cap = 1;
    for (int i = 0; i < n; i++) {
        int ch = (int)r8(a + (unsigned)i);
        if (i == n / 2 && k && out[k - 1] != ' ') { out[k++] = ' '; cap = 1; }
        if (ch < 33 || ch > 126) { if (k && out[k - 1] != ' ') { out[k++] = ' '; cap = 1; } continue; }
        out[k++] = (char)(cap ? toupper(ch) : tolower(ch)); cap = 0;
    }
    while (k && out[k - 1] == ' ') k--;
    out[k] = 0;
}
static void gear_name(int n, char *out) { out[0] = 0; if (n < 108) tidy(0x110E8 + (unsigned)n * 14, 14, out); }
static void item_name(int code, char *out) {
    unsigned t = 0x10E02 + r16(0x10E02 + (unsigned)(code >> 4) * 2) + (unsigned)(code & 15) * 8, n = r8(t + 4);
    out[0] = 0; if (n < 12) tidy(0x11034 + n * 12, 12, out);
}
static const char *item_what(int code) {
    switch (code) {
        case 0x10: return "Gives life back";
        case 0x11: return "Food +500";
        case 0x12: return "Leads out of the dungeon";
        case 0x13: return "Sets up a camp";
        case 0x40: return "Attack +1";  case 0x41: return "Attack +2";  case 0x42: return "Attack +3";
        case 0x43: return "Mind +1";    case 0x44: return "Mind +2";    case 0x45: return "Mind +3";
        case 0x46: return "Defense +1"; case 0x47: return "Defense +2"; case 0x48: return "Defense +3";
        case 0x50: return "Keeps you healthy";
        case 0x51: return "You do not get hungry";
        case 0x52: return "Food heals you";
        case 0x53: return "Makes you ill";
        case 0x54: return "You move faster";
    }
    return "";
}
// ---- the right side: the hero, below it what one carries, and the enemies near by
#define RX 203
static void line(int y, const char *what, const char *v, uint16_t c) { ui_text(&font_11, RX + 5, y, what, GREY); ui_text_r(&font_11, 316, y, v, c); }
static void draw_side(int page) {
    char s[32]; int cond = I.cond & 7;
    static const char *const shorter[8] = { "", "Poison", "Dizzy", "Slow", "Asleep", "Dead", "Peril", "Hungry" };
    RpgMember m = { I.cls < 6 ? cls_name[I.cls] : "Hero", I.level, I.life, I.lifem, 0, -1, shorter[cond], have_face ? face : NULL, 24, 24 };
    rpg_party(&m, 1);                                              // y 18-63
    snprintf(s, sizeof s, "%d", I.food); ui_text(&font_11, 233, 47, "Food", GREY); ui_text_r(&font_11, 316, 47, s, I.food < 200 ? RPG_RED : WHITE); ui_bar(233, 60, 83, 2, I.food, 1000, RGB(230, 160, 60));
    ui_box(RX, 65, 117, 33);
    snprintf(s, sizeof s, "%d", I.magic); line(67, "Magic", s, RGB(120, 200, 255));
    snprintf(s, sizeof s, "%d", I.keys); line(82, "Keys", s, I.keys ? GOLD : WHITE);
    ui_box(RX, 99, 117, 107);
    if (I.nbar && page == 0) {
        static const char *const kn[4] = { "Monster", "Nest", "Boss", "Crystal" };
        ui_text(&font_11, RX + 5, 101, "Enemies", GOLD);
        for (int k = 0; k < I.nbar; k++) {
            int y = 116 + k * 22, low = I.bar[k].hp * 4 < I.bar[k].max;
            snprintf(s, sizeof s, "%d/%d", I.bar[k].hp, I.bar[k].max); line(y, kn[I.bar[k].kind], s, low ? RPG_RED : WHITE);
            ui_bar(RX + 5, y + 14, 108, 4, I.bar[k].hp, I.bar[k].max, low ? RPG_RED : RPG_GREEN);
        }
        return;
    }
    static const char *const sn[4] = { "Attack", "Mind", "Defense", "Agility" };
    for (int k = 0; k < 4; k++) {
        if (I.plus[k]) snprintf(s, sizeof s, "%d +%d", I.stat[k], I.plus[k]); else snprintf(s, sizeof s, "%d", I.stat[k]);
        line(103 + k * 16, sn[k], s, I.plus[k] ? RGB(150, 255, 170) : WHITE);
    }
    snprintf(s, sizeof s, "%lu", (unsigned long)I.exp); line(170, "Exp", s, WHITE);
    if (I.next >= 0) { snprintf(s, sizeof s, "%ld", (long)I.next); line(186, "Next level", s, WHITE); }
}
static void draw_items(void) {
    char s[32], t[24]; int k = 0, kinds = 0, y = 22;
    ui_box(0, RPG_MY, RPG_MW, RPG_MH_FULL);
    static const char *const gn[4] = { "Weapon", "Guard", "Armor", "Amulet" };
    for (int i = 0; i < 4; i++, y += 15) {
        if (i < 3) gear_name(I.weapon[i], t); else if (I.amulet >= 0x50 && I.amulet <= 0x54) item_name(I.amulet, t); else strcpy(t, "-");
        ui_text(&font_11, 7, y, gn[i], GREY); ui_text_r(&font_11, 194, y, t, WHITE);
    }
    ui_rect(6, y + 1, 189, 1, UI_LINE); y += 4;
    for (int i = 0; i < I.nitem; i++) { int f = 0; for (int j = 0; j < i; j++) f |= I.item[j] == I.item[i]; kinds += !f; }
    if (item_page * 4 >= kinds) item_page = 0;
    for (int i = 0; i < I.nitem; i++) {
        int n = 0, seen = 0, q;
        for (int j = 0; j < I.nitem; j++) if (I.item[j] == I.item[i]) { n++; seen |= j < i; }
        if (seen) continue;
        q = k++ - item_page * 4; if (q < 0 || q > 3) continue;
        item_name(I.item[i], t); ui_text(&font_11, 7, y + q * 26, t, WHITE);
        if (n > 1) { snprintf(s, sizeof s, "x%d", n); ui_text_r(&font_11, 194, y + q * 26, s, GOLD); }
        ui_text(&font_11, 15, y + q * 26 + 12, item_what(I.item[i]), GREY);
    }
    if (!k) ui_text_c(&font_14, RPG_MW / 2, 125, "You carry nothing", GREY);
    snprintf(s, sizeof s, kinds > 4 ? "%d of %d, touch for more" : "%d of %d", I.nitem, I.room); ui_text_r(&font_11, 194, 191, s, GREY);
}
static void draw_map(void) {
    const Way *W = &g_way; int H = W->what[0] ? RPG_MH : RPG_MH_FULL;
    int far = 0; rpg_area(H);
    if (!M.ok) { rpg_next(W->what, W->where); ui_text_c(&font_11, RPG_MW / 2, 85, "Drawing the map...", GREY); return; }
    int fit = 12; while (fit > 3 && (M.cols * fit > RPG_MW || M.rows * fit > RPG_MH)) fit--;      // points for one block of the level: as large as the room allows,
    int z = fit < 6 ? zoom ? fit : 6 : zoom ? 12 : fit;            // a big one scrolls; a touch shows all of it, or a small one larger
    int w = M.cols * z, h = M.rows * z;
#define PX(v) (((int)(v) - 0x1000) * z >> 4)                       // place in the world -> pixel of the picture
    int ox = (I.nhero ? PX(I.hero[0].x) : 0) - RPG_MW / 2, oy = (I.nhero ? PX(I.hero[0].y) : 0) - H / 2;
    if (ox > w - RPG_MW) ox = w - RPG_MW;
    if (ox < 0) ox = w < RPG_MW ? (w - RPG_MW) / 2 : 0;
    if (oy > h - H) oy = h - H;
    if (oy < 0) oy = h < H ? (h - H) / 2 : 0;
    for (int r = oy > 0 ? oy / z : 0; r < M.rows && r * z - oy < H; r++) for (int c = ox > 0 ? ox / z : 0; c < M.cols && c * z - ox < RPG_MW; c++) {
        int n = M.map[(r << (4 + M.shift)) + c]; const uint16_t *d = block(n, z);
        if (M.black) {                             // no light in this room: walls and floor, so that one finds the way
            unsigned t = r8(0x57C00 + (unsigned)n); static uint16_t flat[144];
            uint16_t f = t == 1 || t == 6 || t == 11 || t == 17 ? RGB(74, 78, 120) : t == 2 ? RPG_YELLOW : t == 3 ? RGB(130, 100, 60) : t == 4 ? RGB(100, 90, 90) : RGB(22, 24, 44);
            for (int k = 0; k < z * z; k++) flat[k] = f;
            d = flat;
        }
        for (int y = 0; y < z; y++) { int sy = r * z - oy + y; if (sy < 0 || sy >= H) continue;
            for (int x = 0; x < z; x++) { int sx = c * z - ox + x; if (sx >= 0 && sx < RPG_MW) { unsigned v = d[y * z + x]; ui_fb[RPG_MY + sy][sx] = M.black ? (uint16_t)v : (uint16_t)(M.light5[v >> 11] << 11 | M.light6[v >> 5 & 63] << 5 | M.light5[v & 31]); } } }
    }
#define SX(v) (PX(v) - ox)
#define SY(v) (RPG_MY + PX(v) - oy)
#define DOT(P, c1, c2) for (int b = -2; b < 2; b++) for (int a = -2; a < 2; a++) rpg_mpix(SX((P).x) + a, SY((P).y) + b, a == -2 || a == 1 || b == -2 || b == 1 ? c1 : c2)
    for (int k = 0; k < I.nbox; k++) DOT(box[k], RGB(20, 40, 60), RGB(120, 230, 255));
    if (I.nhero) rpg_you(SX(I.hero[0].x), SY(I.hero[0].y)); else rpg_you(-99, -99);
    if (W->kind) {                                                 // the goal: one red dot. Out of sight: where the way there leaves the picture
        int x = SX(W->x), y = SY(W->y), out = x < 0 || x >= RPG_MW || y < RPG_MY || y >= RPG_MY + H;
        for (int k = 0; out && k < W->ntrail; k++) {
            int c = W->trail[k], u = SX(0x1008 + c % M.cols * 16), v = SY(0x1008 + c / M.cols * 16);
            if (u < 4 || u >= RPG_MW - 4 || v < RPG_MY + 4 || v >= RPG_MY + H - 4) { x = u; y = v; break; }
        }
        rpg_goal(x, y); far = out && W->kind == AT_EXIT;
    }
    rpg_next(W->what, far ? "Follow the red dot" : W->where);
}
void info_draw(int page) {
    char s[24];
    ui_background();
    if (!I.ok) { ui_text_c(&font_14, 160, 90, info_tab[page], GOLD); ui_text_c(&font_11, 160, 112, "This page fills in once the adventure begins.", GREY); return; }
    snprintf(s, sizeof s, "%lu gold", (unsigned long)I.gold); rpg_title(way_place(), s);
    draw_side(page);
    if (page == 0) draw_map(); else draw_items();
}
int info_touch(int page, int x, int y) {
    if (!I.ok || y < RPG_MY || x >= RPG_MW) return 0;
    if (page) item_page++; else zoom ^= 1;
    return 1;
}
