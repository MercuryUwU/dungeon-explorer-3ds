// The guide of the bottom screen. The way through the whole game stands in way_data.h: for every exit of every room how far it is from
// there to the goal of each part of the story. In the room itself the way is searched in the game's own map, as it is at the moment:
// open doors, broken walls, the lock blocks. If something is in the way (a lock without a key, bars with a switch) the guide points there first.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "md.h"
#include "way.h"
#include "way_data.h"

static unsigned r8(unsigned a) { return C.prg[a & 0x7FFFF]; }
static unsigned r16(unsigned a) { return r8(a) << 8 | r8(a + 1); }
static unsigned r32(unsigned a) { return r16(a) << 16 | r16(a + 2); }
#define GFLAG(n) (r8(0x698A + ((n) >> 3)) >> ((n) & 7) & 1)
#define DFLAG(n) (r8(0x699A + ((n) >> 3)) >> ((n) & 7) & 1)

Way g_way;
#define N 0x2000
#define FAR 0x3FFFFFFF
static uint8_t  at[N], soft[N], away[N], zone[N];                                    // what a cell is; soft: bars with a switch one can shoot; away: an exit, not to be stepped on by chance; zone: a spot that takes one away, no way through it
static int32_t  dist[N]; static uint16_t from[N];
static int cols, rows, area, room, content, start;
static const uint8_t DUN[6] = { 2, 5, 6, 4, 1, 3 }, BOSS[6] = { 11, 10, 8, 13, 12, 9 };

static int cost(int a) {
    switch (a) {
        case 1: case 3: case 6: case 11: case 17: return 0;
        case 2: return 40; // lock
        case 9: return area == 6 && room == 0 ? 0 : 8;             // crates
        case 8: return area == 7 && (content == 1 || content == 6) ? 0 : 8;
        case 4: case 12: case 13: case 15: case 16: return 8;      // breaks when shot
    }
    return 1;
}
static void read_map(void) {
    int sh = (int)r8(0x7468) & 7;
    for (int y = 0; y < rows; y++) { unsigned a = 0x5C000 + (unsigned)(y << (5 + sh)); for (int x = 0; x < cols; x++) at[y * cols + x] = (uint8_t)r8(0x57C00 + (r16(a + (unsigned)x * 2) & 0x3FF)); }
}
static int side(int c, int k) {                                    // the neighbours of a cell, -1 = outside
    int x = c % cols, y = c / cols;
    return k == 0 ? x + 1 < cols ? c + 1 : -1 : k == 1 ? x ? c - 1 : -1 : k == 2 ? y + 1 < rows ? c + cols : -1 : y ? c - cols : -1;
}
static uint16_t stack[N];
static void bars_of(int c0, int kind, void (*f)(int, int)) {       // all the bars that hang together with a cell
    static uint8_t seen[N]; int n = 0;
    memset(seen, 0, (size_t)(cols * rows)); stack[n++] = (uint16_t)c0; seen[c0] = 1;
    while (n) { int c = stack[--n]; for (int k = 0; k < 4; k++) { int s = side(c, k); if (s < 0 || seen[s] || (at[s] != 3 && at[s] != kind)) continue; seen[s] = 1; stack[n++] = (uint16_t)s; if (at[s] == 3) f(s, c0); } }
}
static struct { uint16_t cell; uint16_t next; } pool[N * 4]; static uint16_t head[64]; static int npool;
static int32_t now; static int liked = -1, liked_room;                // the lock shown last: of two as near the guide keeps to one
static void reach(int c, int32_t d, int f) {
    if (d >= dist[c] || npool >= N * 4 - 1) return;
    dist[c] = d; from[c] = (uint16_t)f; npool++; pool[npool].cell = (uint16_t)c; pool[npool].next = head[d & 63]; head[d & 63] = (uint16_t)npool;
}
static void unlock(int c, int by) { reach(c, now + 1, by); }
static uint8_t lock_of[N];                                         // for the plan: which lock (from 1) a lock block or a bar belongs to
static unsigned opened; static int planning;                       // planning: locks are walls, except the opened ones
// Bars with a switch. A shot opens them, and it flies in a straight line, also over water and beams (6), so the place to shoot from can be
// in the next corridor. seat: from this cell the switch n can be shot (bit n); owner: the switch (from 1) that a bar belongs to.
static uint32_t seat[N], shot_open; static uint8_t owner[N]; static uint16_t sw_at[32]; static int nsw;
static void own(int c, int by) { (void)by; if (!owner[c]) owner[c] = (uint8_t)nsw; }
static void prepare(void) {
    memset(soft, 0, (size_t)(cols * rows)); memset(owner, 0, (size_t)(cols * rows)); memset(seat, 0, (size_t)(cols * rows) * sizeof *seat); nsw = 0;
    for (int c = 0; c < cols * rows && nsw < 32; c++) if ((at[c] == 8 || at[c] == 12 || at[c] == 16) && cost(at[c])) {
        int near = 0; for (int k = 0; k < 4; k++) { int s = side(c, k); near |= s >= 0 && at[s] == 3; }
        if (!near) continue;
        sw_at[nsw++] = (uint16_t)c; bars_of(c, 3, own);
        for (int k = 0; k < 4; k++) for (int s = side(c, k), i = 0; s >= 0 && i < 8; s = side(s, k), i++) {
            if (at[s] == 6) continue;
            if (!cost(at[s]) || at[s] == 8 || at[s] == 12 || at[s] == 16 || at[s] == 13 || at[s] == 15 || at[s] == 2 || at[s] == 4 || at[s] == 9) break;
            seat[s] |= 1u << (nsw - 1);
        }
    }
}
static void shoot_from(int c) {                                    // the ways that open when one shoots from here
    uint32_t b = seat[c] & ~shot_open; shot_open |= b;
    for (int n = 0; b; n++, b >>= 1) if (b & 1) for (int q = 0; q < cols * rows; q++) if (owner[q] == n + 1) {
        soft[q] = 1; for (int k = 0; k < 4; k++) { int s = side(q, k); if (s >= 0 && at[s] != 3 && dist[s] <= now) reach(q, now + 8, s); }
    }
}
static int seat_of(int n) {                                        // the nearest place to shoot at switch n from, -1 = none within reach
    int b = -1; for (int c = 0; c < cols * rows; c++) if (seat[c] >> n & 1 && dist[c] < FAR && (b < 0 || dist[c] < dist[b])) b = c;
    return b;
}
static void search(int c0) {
    if (liked_room != (area << 8 | room)) liked = -1;
    int n = cols * rows, idle = 0;
    npool = 0; memset(head, 0, sizeof head); memset(soft, 0, (size_t)n); shot_open = 0;
    for (int c = 0; c < n; c++) dist[c] = FAR;
    start = c0; reach(c0, 0, c0);
    for (now = 0; idle < 64; now++) {
        unsigned p = head[now & 63]; if (!p) { idle++; continue; }
        idle = 0; head[now & 63] = 0;
        for (; p; p = pool[p].next) {
            int c = pool[p].cell; if (dist[c] != now) continue;
            if (seat[c] & ~shot_open) shoot_from(c);
            if (at[c] == 2 && !planning) bars_of(c, 2, unlock);    // the lock opens the bars it belongs to
            for (int k = 0; k < 4; k++) {
                int s = side(c, k), w; if (s < 0 || (zone[c] && zone[c] != zone[start] && zone[s] != zone[c])) continue;
                if (planning && lock_of[s]) w = opened >> (lock_of[s] - 1) & 1 ? 1 : at[s] == 3 && soft[s] ? 1 : 0;
                else w = at[s] == 3 && soft[s] ? 1 : s == liked && at[s] == 2 ? 20 : cost(at[s]);
                if (w) reach(s, now + w + away[s], c);
            }
        }
    }
}
static int cell(int x, int y, int r) {                             // the cell of a place in the world where one can walk, at most r away
    int cx = (x - 0x1000) >> 4, cy = (y - 0x1000) >> 4, best = -1, b = 99;
    cx = cx < 0 ? 0 : cx >= cols ? cols - 1 : cx; cy = cy < 0 ? 0 : cy >= rows ? rows - 1 : cy;
    for (int u = cx - r; u <= cx + r; u++) for (int v = cy - r; v <= cy + r; v++) {
        if (u < 0 || v < 0 || u >= cols || v >= rows || !cost(at[v * cols + u])) continue;
        int d = (u < cx ? cx - u : u - cx) + (v < cy ? cy - v : v - cy); if (d < b) { b = d; best = v * cols + u; }
    }
    return best;
}
static int32_t dist_to(int x, int y) { int c = cell(x, y, 2); return c < 0 ? FAR : dist[c]; }

static int32_t exit_dist(int x, int y) { int c = cell(x, y, 2); return c < 0 || dist[c] >= FAR ? FAR : c == start ? dist[c] : dist[c] - away[c]; }

// ---------------------------------------------------------------- what there is in the room
typedef struct { int32_t d; int x, y; } Spot;
static int item(unsigned k) {                                      // type of thing k of the room, -1 = taken: bit 7 = it has a place among the moving
    unsigned t = r8(0x7604 + k * 2); if (!(t & 0x80)) return (int)t;        // things, that is near the screen; a taken one keeps the bit
    int guard = 0; for (unsigned o = r32(0x6DBE); o >= 0x19000 && o < 0x1A000 && guard < 200; o = r32(o + 0xB40), guard++)
        if (r8(o) & 0x80 && r16(o + 0x17C2) == k * 2 && r16(o + 0x3C0) == 0x800) return (int)(t & 0x7F);
    return -1;
}
static int near_item(int t1, int t2, Spot *s) {                    // things lying there and chests
    int hit = 0;
    for (unsigned k = 0, n = r8(0x7784); k < n && k < 64; k++) {
        int x = (int)r16(0x7684 + k * 2), y = (int)r16(0x7704 + k * 2), t = item(k); if (t < 0 || (t != t1 && t != t2)) continue;
        int32_t d = dist_to(x, y); if (d < s->d) { s->d = d; s->x = x; s->y = y; hit = 1; }
    }
    return hit;
}
static void try_spot(Spot *s, int x, int y, int *hit) { int32_t d = dist_to(x, y); if (d < s->d) { s->d = d; s->x = x; s->y = y; *hit = 1; } }
enum { G_ANY, G_KEY, G_BLOCK, G_EVENT };
static int near_group(int want, int slot, Spot *s, int *nest) {    // nests and groups of monsters that leave something
    int hit = 0;
    for (unsigned k = 0; k < 32; k++) {
        unsigned a = 0x7A7C + k * 0x1C, drop = r8(a + 0xE), kind = r8(a + 1) & 0x7F; int was = hit;
        if (!(r8(a) & 0x80)) continue;
        if (want == G_KEY && drop != 0 && drop != 0x32) continue;
        if (want == G_BLOCK && !(drop == 0x33 || (drop == 0x80 && (slot == 255 || r8(a + 0x19) == (unsigned)slot || (area == 4 && slot & 1 && r8(a + 0x19) == (unsigned)slot - 1))))) continue;
        if (want == G_EVENT && !r16(a + 0x14)) continue;
        if (!kind) { try_spot(s, (int)r16(a + 6), (int)r16(a + 8), &hit); if (hit && !was) *nest = 1; continue; }
        int guard = 0; for (unsigned o = r32(0x6DB6); o >= 0x19000 && o < 0x1A000 && guard < 200; o = r32(o + 0xB40), guard++)
            if (r8(o) & 0x80 && (r32(o + 0x2800) & 0x7FFFF) == a) { try_spot(s, (int)r16(o + 0xDC0), (int)r16(o + 0xF00), &hit); if (hit && !was) *nest = 0; }
    }
    return hit;
}
static int near_enemy(int px, int py, Spot *s) {                   // as the crow flies; bosses have a list of their own
    int hit = 0;
    for (int l = 0; l < 2; l++) { int guard = 0;
        for (unsigned o = r32(l ? 0x6DBA : 0x6DB6); o >= 0x19000 && o < 0x1A000 && guard < 200; o = r32(o + 0xB40), guard++) {
            if (!(r8(o) & 0x80) || r8(o + 0x1F40) == 0xFF) continue;
            int x = (int)r16(o + 0xDC0), y = (int)r16(o + 0xF00), d = (x - px) * (x - px) + (y - py) * (y - py) + (l ? 0 : 1 << 20) + (r8(o + 0x1F40) ? 0 : 1 << 19);     // class 0: what they throw
            if (d < s->d) { s->d = d; s->x = x; s->y = y; hit = 1; }
        }
    }
    return hit;
}

// ---------------------------------------------------------------- choosing
static void say(const char *what, const char *where) { snprintf(g_way.what, sizeof g_way.what, "%s", what); snprintf(g_way.where, sizeof g_way.where, "%s", where); }
static void aim(int kind, int x, int y, int dir) { g_way.kind = kind; g_way.x = x; g_way.y = y; g_way.dir = dir; }
static uint16_t path[N]; static int npath;                         // the whole way, backwards
static void trail_to(int x, int y) {                               // every third cell of the way
    int c = cell(x, y, 2), n = 0; g_way.ntrail = 0; npath = 0;
    if (c < 0 || dist[c] >= FAR) return;
    while (c != start && n < N) { path[n++] = (uint16_t)c; c = from[c]; }
    npath = n;
    for (int i = n - 3; i > 1 && g_way.ntrail < 96; i -= 3) g_way.trail[g_way.ntrail++] = path[i];
}
static void go(int kind, Spot s, const char *what, const char *where) { aim(kind, s.x, s.y, 0); trail_to(s.x, s.y); say(what, where); }
static int shoot(int n) {
    int b = seat_of(n), c = sw_at[n]; if (b < 0) return 0;
    trail_to(0x1008 + b % cols * 16, 0x1008 + b / cols * 16); aim(AT_THING, 0x1008 + c % cols * 16, 0x1008 + c / cols * 16, 0); say("Shoot the switch", "It opens the bars"); return 1;
}
static int need_key;                                               // the way found goes through a lock, and there is no key
static int obstacle(int x, int y, int keys);
// something between here and x, y? Then that comes first
static int obstacle(int x, int y, int keys) {
    static uint16_t w[N]; int c = cell(x, y, 2), n = 0;
    if (c < 0 || dist[c] >= FAR) return 0;
    for (; n < N; c = from[c]) { w[n++] = (uint16_t)c; if (c == start) break; }
    while (n--) {
        c = w[n]; Spot s = { 0, 0x1008 + c % cols * 16, 0x1008 + c / cols * 16 };
        if (at[c] == 2) { liked = c; liked_room = area << 8 | room; if (!keys) need_key = 1; go(AT_THING, s, "Open the lock", keys ? "Walk into it, you have a key" : "It needs a key"); return 1; }
        if (at[c] == 4 || at[c] == 9) { go(AT_THING, s, at[c] == 9 ? "Break the crates" : "Break the wall", "Shoot it to get through"); return 1; }
        if (at[c] == 3 && owner[c] && soft[c]) return shoot(owner[c] - 1);                       // bars: their switch
    }
    return 0;
}
static int stage_now(void) {
    int k = 0; while (k < 6 && GFLAG(k)) k++;
    for (int i = 0; i < 6; i++) if ((area == DUN[i] || area == BOSS[i]) && !GFLAG(i)) k = i;       // in a dungeon: its own boss
    if (k == 5 && area == 3 && !DFLAG(0x20)) return 6;
    if (k < 6) return k;
    if (GFLAG(6) && area == 7) for (int g = 0; g < WAY_GATES; g++) if (!DFLAG(WAY_GATE[g].flag)) return 9 + g;
    return GFLAG(6) ? 8 : 7;
}
static int first, last;                                            // the exits of this room in WAY_EXIT
static int has_events(void) { for (int i = 0; i < (int)(sizeof WAY_EVENT / sizeof *WAY_EVENT); i++) if (WAY_EVENT[i].area == area && WAY_EVENT[i].room == content) return 1; return 0; }
static void mark_exits(void) {
    memset(away, 0, (size_t)(cols * rows)); memset(zone, 0, (size_t)(cols * rows));
    for (int i = first; i < last; i++) if (WAY_EXIT[i].kind == 0 || WAY_EXIT[i].kind == 5) { int u = (WAY_EXIT[i].x - 0x1000) >> 4, v = (WAY_EXIT[i].y - 0x1000) >> 4; if (u < cols && v < rows) away[v * cols + u] = 20; }
    unsigned a = r32(0x742E);                                      // regions are boxes: middle, half width, half height
    for (int i = 0; i < 24 && r8(a) != 0xFF; i++, a += 12) {
        if ((r8(a) & 0x7F) < 0x10 || r8(a) & 0x80) continue;
        int x = (int)r16(a + 2) - 0x1000, y = (int)r16(a + 4) - 0x1000, w = (int)r8(a + 6), h = (int)r8(a + 7);
        for (int v = (y - h) >> 4; v <= (y + h - 1) >> 4; v++) for (int u = (x - w) >> 4; u <= (x + w - 1) >> 4; u++) if (u >= 0 && v >= 0 && u < cols && v < rows) zone[v * cols + u] = (uint8_t)(i + 1);
    }
}
static int cell_at(int x, int y) { int u = (x - 0x1000) >> 4, v = (y - 0x1000) >> 4; return u >= 0 && v >= 0 && u < cols && v < rows ? v * cols + u : -1; }
static int shut(int i) {                                           // a region that is switched off, or stairs that are not there yet
    if (WAY_EXIT[i].region) return (r8(r32(0x742E) + (unsigned)WAY_EXIT[i].idx * 12) & 0x80) != 0;
    int c = cell_at(WAY_EXIT[i].x, WAY_EXIT[i].y); return WAY_EXIT[i].kind == 0 && c >= 0 && at[c] != 5;
}
static int event_done(int i) {
    if (WAY_EVENT[i].kind == 2) { for (int f = 5; f <= WAY_EVENT[i].flag; f++) if (!DFLAG(f)) return 0; return 1; }      // six crystals, each opens a piece of the way
    if (WAY_EVENT[i].flag != 255) return DFLAG(WAY_EVENT[i].flag);
    if (WAY_EVENT[i].u == 255 || WAY_EVENT[i].u >= cols || WAY_EVENT[i].v >= rows) return 0;
    int c = WAY_EVENT[i].v * cols + WAY_EVENT[i].u;
    if (WAY_EVENT[i].kind == 3) return cost(at[c - cols]) && cost(at[c]) && cost(at[c + cols]);
    return WAY_EVENT[i].kind == 5 ? at[c] == 5 : cost(at[c]) != 0;
}
static int idle_lock(int i) {                                      // a lock that is not there yet, and the monsters that bring it are out of reach
    if (area != 4 || WAY_EVENT[i].kind != 0 || WAY_EVENT[i].slot == 255 || !(WAY_EVENT[i].slot & 1)) return 0;
    int c = cell_at(WAY_EVENT[i].x, WAY_EVENT[i].y), nest = 0; Spot m = { FAR, 0, 0 };
    return c >= 0 && at[c] != 2 && at[c + 1] != 2 && at[c + cols] != 2 && !r16(r32(0x7442) + (unsigned)(WAY_EVENT[i].slot - 1) * 6) && !near_group(G_BLOCK, WAY_EVENT[i].slot, &m, &nest);
}
static int near_statue(Spot *s) {                                  // three of the eight statues work, the game draws lots; it marks them in its list
    int hit = 0; unsigned a = r32(0x7426);
    for (int k = 0; k < 64 && r8(a) != 0xFF; k++, a += 6) {
        if (r8(a) & 0x80) continue;
        int x = (int)r16(a) + 8, y = (int)r16(a + 2) + 8, c = cell_at(x, y); if (c >= 0 && at[c] == 13) try_spot(s, x, y, &hit);
    }
    return hit;
}

// ---------------------------------------------------------------- keys and locks
// In a room with locks: which keys to take and which locks to open. All orders are tried, cheapest first; every try needs a search of
// the map, so only a few are done each time the page asks (plan_step), and the old advice stays until the new one is ready.
#define NP 12
static struct { int32_t d; uint16_t open, took; uint8_t pos, step, done; } ps[700]; static int nps;
static struct { uint16_t open; uint8_t pos; int32_t lock[NP], key[NP], out[4]; int16_t exit[4]; } fl[128]; static int nfl;
static struct { int n, nk, st, keys, from, px, py; uint16_t at[NP]; Spot key[NP]; uint16_t kc[NP]; uint8_t nest[NP]; int32_t kd[NP]; int32_t best; int exit, step; } P;
static void number(int c, int by) { lock_of[c] = lock_of[by]; }
static void add_key(int x, int y, int more, int nest) {
    int c = cell(x, y, 2); if (c < 0 || P.nk >= NP) return;
    P.key[P.nk].x = x; P.key[P.nk].y = y; P.kc[P.nk] = (uint16_t)c; P.nest[P.nk] = (uint8_t)nest; P.kd[P.nk++] = more;
}
static void push(int32_t d, unsigned open, unsigned took, int pos, int step) {
    if (nps < 700) { ps[nps].d = d; ps[nps].open = (uint16_t)open; ps[nps].took = (uint16_t)took; ps[nps].pos = (uint8_t)pos; ps[nps].step = (uint8_t)step; ps[nps++].done = 0; }
}
static int plan_begin(int c0, int st, int keys) {
    memset(lock_of, 0, (size_t)(cols * rows)); P.n = P.nk = 0;
    for (int c = 0; c < cols * rows; c++) if (at[c] == 2 && !lock_of[c] && P.n < NP) {
        P.at[P.n] = (uint16_t)c; lock_of[c] = (uint8_t)++P.n; bars_of(c, 2, number);
        for (int q = 0; q < cols * rows; q++) if (at[q] == 2 && !lock_of[q]) for (int k = 0; k < 4; k++) { int s = side(q, k); if (s >= 0 && lock_of[s] == P.n) { lock_of[q] = (uint8_t)P.n; bars_of(q, 2, number); break; } }
    }
    if (!P.n) return 0;
    for (unsigned k = 0, n = r8(0x7784); k < n && k < 64; k++) { int t = item(k); if (t == 0 || t == 0x32) add_key((int)r16(0x7684 + k * 2), (int)r16(0x7704 + k * 2), 0, 0); }
    for (unsigned k = 0; k < 32; k++) { unsigned a = 0x7A7C + k * 0x1C, drop = r8(a + 0xE); if (r8(a) & 0x80 && !(r8(a + 1) & 0x7F) && (drop == 0 || drop == 0x32)) add_key((int)r16(a + 6), (int)r16(a + 8), 60, 1); }
    P.st = st; P.keys = keys; P.from = c0; P.best = FAR; P.exit = P.step = -1; nps = nfl = 0; push(0, 0, 0, 0, 0);
    return 1;
}
static int bits(unsigned v) { int n = 0; for (; v; v &= v - 1) n++; return n; }
static int flood(unsigned open, int pos) {                         // the ways from a place with some locks open
    for (int i = 0; i < nfl; i++) if (fl[i].open == open && fl[i].pos == pos) return i;
    if (nfl >= 128) return -1;
    opened = open; planning = 1; search(pos == 0 ? P.from : pos <= NP ? P.at[pos - 1] : P.kc[pos - 1 - NP]); planning = 0;
    int f = nfl++; fl[f].open = (uint16_t)open; fl[f].pos = (uint8_t)pos;
    for (int i = 0; i < P.n; i++) {
        fl[f].lock[i] = FAR; if (open >> i & 1) continue;
        for (int c = 0; c < cols * rows; c++) if (at[c] == 2 && lock_of[c] == i + 1) for (int k = 0; k < 4; k++) { int s = side(c, k); if (s >= 0 && dist[s] < fl[f].lock[i]) { fl[f].lock[i] = dist[s] + 1; } }
    }
    for (int i = 0; i < P.nk; i++) fl[f].key[i] = dist[P.kc[i]] < FAR ? dist[P.kc[i]] + P.kd[i] : FAR;
    for (int q = 0; q < 4; q++) fl[f].out[q] = FAR;
    for (int i = first; i < last; i++) {
        int32_t d = exit_dist(WAY_EXIT[i].x, WAY_EXIT[i].y); if (d >= FAR || shut(i)) continue;
        for (int q = 0; q < 4; q++) if (WAY_COST[P.st][i][q] != 65535 && d + WAY_COST[P.st][i][q] < fl[f].out[q]) { fl[f].out[q] = d + WAY_COST[P.st][i][q]; fl[f].exit[q] = (int16_t)i; }
    }
    return f;
}
static int plan_step(void) {                                       // 1 = the plan is ready
    for (int had = nfl; nfl < had + 2;) {
        int b = -1; for (int i = 0; i < nps; i++) if (!ps[i].done && (b < 0 || ps[i].d < ps[b].d)) b = i;
        if (b < 0 || ps[b].d >= P.best) return 1;
        ps[b].done = 1;
        unsigned open = ps[b].open, took = ps[b].took; int32_t d = ps[b].d; int pos = ps[b].pos, step = ps[b].step, twice = 0;
        for (int i = 0; i < nps && !twice; i++) twice = i != b && ps[i].done && ps[i].open == open && ps[i].took == took && ps[i].pos == pos;
        if (twice) continue;
        int f = flood(open, pos), have = P.keys + bits(took) - bits(open), q = have > 3 ? 3 : have; if (f < 0) return 1;
        if (fl[f].out[q] < FAR && d + fl[f].out[q] < P.best) { P.best = d + fl[f].out[q]; P.step = step; P.exit = fl[f].exit[q]; }
        for (int i = 0; i < P.n; i++) if (have > 0 && fl[f].lock[i] < FAR) push(d + fl[f].lock[i] + 10, open | 1u << i, took, 1 + i, step ? step : 1 + i);
        for (int i = 0; i < P.nk; i++) if (!(took >> i & 1) && fl[f].key[i] < FAR) push(d + fl[f].key[i], open, took | 1u << i, 1 + NP + i, step ? step : 1 + NP + i);
    }
    return 0;
}
static int is_boss(void) { if (area == 15) return 1; for (int i = 0; i < 6; i++) if (area == BOSS[i]) return 1; return 0; }
static char goal[40];
static void leave(int e, int keys) {
    int x = WAY_EXIT[e].x, y = WAY_EXIT[e].y;
    if (obstacle(x, y, keys)) return;
    static const char *const how[6] = { "Take the door at the red dot", "Leave on the left", "Leave on the right", "Leave at the top", "Leave at the bottom", "Go to the red dot" };
    aim(AT_EXIT, x, y, WAY_EXIT[e].kind); trail_to(x, y); say(goal, how[WAY_EXIT[e].kind]);
}
static void clear(void) { memset(&g_way, 0, sizeof g_way); npath = 0; }
static int fetch(int keys);
static int choose(int px, int py, int keys, int noplan) {          // 0 = a plan is needed
    int st = stage_now(), dn = st == 6 ? 5 : st, k = 0;
    if (is_boss()) { clear(); Spot s = { FAR, 0, 0 }; if (near_enemy(px, py, &s)) aim(AT_ENEMY, s.x, s.y, 0); say(area == 15 ? "Defeat the last boss" : "Defeat the boss", ""); for (int i = 0; i < 6; i++) if (area == BOSS[i] && GFLAG(i)) { g_way.kind = 0; say("The boss is beaten", ""); } return 1; }
    int inside = dn < 6 ? area == DUN[dn] : area == 7;
    if (dn < 6) snprintf(goal, sizeof goal, inside ? "Find the boss of dungeon %d" : "Go to dungeon %d", dn + 1); else snprintf(goal, sizeof goal, inside ? "Find the last boss" : "Go to the last labyrinth");
    int c0 = cell(px, py, 2); if (c0 < 0) { clear(); say(goal, ""); return 1; }
    while (WAY_ROOM[k].area != 255 && (WAY_ROOM[k].area != area || WAY_ROOM[k].room != content)) k++;
    first = last = 0; if (WAY_ROOM[k].area != 255) { first = WAY_ROOM[k].first; last = WAY_ROOM[k + 1].first; }
    mark_exits(); prepare();
    if (!noplan && !has_events() && plan_begin(c0, st, keys)) return 0;
    static int held = -1;
    clear(); planning = need_key = 0; search(c0);
    int q = keys > 3 ? 3 : keys, plain = 1;
    int32_t best = FAR; int be = -1, bv = -1, off = -1; int32_t offd = FAR;
    for (int i = 0; i < (int)(sizeof WAY_EVENT / sizeof *WAY_EVENT); i++) if (WAY_EVENT[i].area == area && WAY_EVENT[i].room == content && WAY_EVENT[i].kind == 0) plain = 0;
    if (!plain) q = 0;
    int32_t with = FAR; Spot key = { FAR, 0, 0 };
    for (int i = first; i < last; i++) {
        if (WAY_COST[st][i][q] == 65535) continue;
        int32_t d = exit_dist(WAY_EXIT[i].x, WAY_EXIT[i].y); if (d >= FAR) continue;
        if (q < 3 && WAY_COST[st][i][q + 1] != 65535 && d + WAY_COST[st][i][q + 1] < with) with = d + WAY_COST[st][i][q + 1];
        d += WAY_COST[st][i][q];
        if (shut(i)) { if (d < offd) { offd = d; off = i; } } else if (d < best) { best = d; be = i; }
    }
    int other = 0;                                                 // there is one that can be done now
    for (int i = 0; i < (int)(sizeof WAY_EVENT / sizeof *WAY_EVENT); i++) if (WAY_EVENT[i].area == area && WAY_EVENT[i].room == content && WAY_EVENT[i].cost[st] != 65535 && !event_done(i) && dist_to(WAY_EVENT[i].x + 8, WAY_EVENT[i].y + 8) < FAR && !idle_lock(i)) other = 1;
    for (int i = 0; i < (int)(sizeof WAY_EVENT / sizeof *WAY_EVENT); i++) {
        if (WAY_EVENT[i].area != area || WAY_EVENT[i].room != content || WAY_EVENT[i].cost[st] == 65535) continue;
        if (event_done(i)) continue;
        int32_t d = dist_to(WAY_EVENT[i].x + 8, WAY_EVENT[i].y + 8); if (d >= FAR) continue;
        if (idle_lock(i) && other) d += 5000;
        d += WAY_EVENT[i].cost[st]; if (i == held) d = d > 60 ? d - 60 : 0;       // of two as near: the one from before
        if (d < best) { best = d; bv = i; be = -1; }
    }
    held = bv;
    if (st > 8 && content == 7) for (int n = 0; n < nsw; n++) if (sw_at[n] == WAY_GATE[st - 9].v * cols + WAY_GATE[st - 9].u) {
        int b = seat_of(n), c; if (b < 0 || dist[b] >= best) continue;
        c = b; int first_thing = obstacle(0x1008 + c % cols * 16, 0x1008 + c / cols * 16, keys);
        if (!first_thing) shoot(n);
        return 1;
    }
    if (plain && with < best && near_item(0, 0x32, &key) && key.d + with < best) { if (!obstacle(key.x, key.y, keys)) go(AT_THING, key, "Get the key", "You need it for a lock"); return 1; }
    if (st >= 8 && area == 7 && content == 1 && dist_to(0x1118, 0x1048) >= FAR && at[start] != 3 && py < 0x1170 && px > 0x1068 && px < 0x11D0) { clear(); say(goal, "The gate opens now"); return 1; }
    if (st == 7 && area == 7 && content == 1 && DFLAG(0) && !DFLAG(1)) {    // the second switch is behind the doors on the other side
        static const uint16_t D[3][2] = { { 0x11A8, 0x1158 }, { 0x11F8, 0x10A8 }, { 0x1088, 0x10A8 } };
        for (int i = 0; i < 3; i++) if (dist_to(D[i][0], D[i][1]) < FAR) {
            Spot s = { 0, D[i][0], D[i][1] }; go(i ? AT_EXIT : AT_THING, s, i ? goal : "Shoot the switch", i ? "Take the door at the red dot" : "It opens the way"); return 1;
        }
    }
    if (st == 7 && area == 7 && content == 1 && DFLAG(0) && DFLAG(1)) {
        Spot s = { 0, 0x1118, 0x118C }, g = { FAR, 0, 0 };
        if (at[cell_at(0x10D8, 0x10B8)] != 3 && r32(0x6DBA) && near_enemy(px, py, &g)) { aim(AT_ENEMY, g.x, g.y, 0); say("Defeat the guardian", "Then the gate is open"); return 1; }
        for (int i = 0; i < 2 && dist_to(s.x, s.y) >= FAR; i++) if (dist_to(i ? 0x11A8 : 0x1088, 0x10A8) < FAR) { s.x = i ? 0x11A8 : 0x1088; s.y = 0x10A8; go(AT_EXIT, s, goal, "Take the door at the red dot"); return 1; }
        go(AT_THING, s, "Stand in the middle", "The gate opens"); return 1;
    }
    // the lava caves: the last lock takes a key from a room where one passes earlier, and a key left behind there is gone later
    if (st >= 5 && st <= 6 && area == 3 && (content == 4 || content == 6) && keys < 2 && (st == 6 || !keys) && fetch(keys)) return 1;
    if (off >= 0 && offd < best) {                                 // the way is still shut: in the fields all nests have to go first
        Spot s = { FAR, 0, 0 }; int nest = 0;
        if (near_group(G_EVENT, 0, &s, &nest) || near_group(G_ANY, 0, &s, &nest)) { go(AT_ENEMY, s, nest ? "Destroy the monster nests" : "Beat the monsters", "All of them open the way"); return 1; }
        if (bv < 0) be = off;
    }
    if (bv >= 0) {
        Spot s = { 0, WAY_EVENT[bv].x + 8, WAY_EVENT[bv].y + 8 }; int slot = WAY_EVENT[bv].slot, nest = 0;
        if (WAY_EVENT[bv].kind == 2) {
            Spot q = { FAR, 0, 0 };
            if (near_group(G_EVENT, 0, &q, &nest) || near_group(G_ANY, 0, &q, &nest)) go(AT_ENEMY, q, "Destroy the six outer nests", "Each opens a piece of the way"); else say(goal, "");
            return 1;
        }
        if (WAY_EVENT[bv].kind == 3) {
            Spot q = { FAR, 0, 0 };
            if (near_statue(&q)) { if (!obstacle(q.x, q.y, keys)) go(AT_THING, q, "Shoot this statue", "Three statues open the gate"); return 1; }
            say(goal, ""); return 1;
        }
        if (WAY_EVENT[bv].kind == 4) {                             // four stones: a picture appears when each was hit so many times
            static const uint8_t need[4] = { 3, 2, 4, 3 }; char t[40];
            int bad = 0; for (int k = 0; k < 4; k++) bad |= !(r8(0x69BA) >> k & 1) && at[cell_at(0x11B0 + (k & 1) * 32, 0x1060 + (k >> 1) * 32)] != 15;
            if (bad) {                // one shot too many: they are back after leaving the room
                int b = -1; int32_t bd = FAR; for (int i = first; i < last; i++) { int32_t d = exit_dist(WAY_EXIT[i].x, WAY_EXIT[i].y); if (d < bd && !shut(i)) { bd = d; b = i; } }
                if (b >= 0) leave(b, keys);
                say("One shot too many", "Leave this room and come back"); return 1;
            }
            for (int k = 0; k < 4; k++) if (!(r8(0x69BA) >> k & 1)) {
                int left = need[k] - (int)r8(0x69CA + (unsigned)k); if (left < 1) left = 1;
                s.x = 0x11B0 + (k & 1) * 32; s.y = 0x1060 + (k >> 1) * 32; go(AT_THING, s, "", "");
                snprintf(t, sizeof t, left == 1 ? "Shoot this stone once" : "Shoot this stone %d times", left); say(t, "Not once more, or it goes wrong"); return 1;
            }
            return 1;
        }
        if (WAY_EVENT[bv].kind == 5) { if (!obstacle(s.x, s.y, keys)) go(AT_ENEMY, s, "Destroy the nest", "The stairs are under it"); return 1; }
        if (WAY_EVENT[bv].kind == 1) {
            int c = cell_at(s.x, s.y); Spot q = { FAR, 0, 0 };
            if (c >= 0 && at[c] != 13 && at[c] != 8 && at[c] != 12 && at[c] != 16 && at[c] != 15 && at[c] != 1 && (near_group(G_EVENT, 0, &q, &nest) || near_group(G_ANY, 0, &q, &nest))) { go(AT_ENEMY, q, nest ? "Destroy the nest" : "Beat the monsters", "Then the way goes on"); return 1; }
            if (!obstacle(s.x, s.y, keys)) go(AT_THING, s, "Shoot the switch", "It opens the way"); return 1;
        }
        int lx = (WAY_EVENT[bv].x - 0x1000) >> 4, ly = (WAY_EVENT[bv].y - 0x1000) >> 4, here = 0;
        for (int v = ly; v <= ly + 1; v++) for (int u = lx; u <= lx + 1; u++) if (u < cols && v < rows && at[v * cols + u] == 2) here = 1;
        if (!here) {                                               // the lock is not there yet
            Spot q = { 24, 0, 0 }, m = { FAR, 0, 0 }; int c = 0;
            for (unsigned i = 0, n = r8(0x7784); i < n && i < 64; i++) if (item(i) == 0x33) {
                int x = (int)r16(0x7684 + i * 2), y = (int)r16(0x7704 + i * 2), dx = x - s.x, dy = y - s.y; dx = dx < 0 ? -dx : dx; dy = dy < 0 ? -dy : dy;
                if (dx + dy < 40) { q.x = x; q.y = y; c = 1; }
            }
            if (c) { if (!obstacle(q.x, q.y, keys)) go(AT_THING, q, "Open the chest", "Shoot it, a lock is inside"); return 1; }
            int fx = WAY_EVENT[bv].px, fy = WAY_EVENT[bv].py;      // the lock before it; the game's list knows the place of those that monsters leave
            if (area == 4 && slot != 255 && slot & 1) { unsigned l = r32(0x7442) + (unsigned)(slot - 1) * 6; if (r16(l)) { fx = (int)r16(l); fy = (int)r16(l + 2); } }
            if (fx) { int f = cell_at(fx, fy); if (f >= 0 && at[f] == 2) { s.x = fx + 8; s.y = fy + 8; here = 1; } }
            for (int i = 0; !here && i < (int)(sizeof WAY_EVENT / sizeof *WAY_EVENT); i++)       // another lock of this room is there: that one first
                if (WAY_EVENT[i].area == area && WAY_EVENT[i].room == content && WAY_EVENT[i].kind == 0 && WAY_EVENT[i].flag == 255 && WAY_EVENT[i].cost[st] != 65535)
                    for (int v = 0; v < 2; v++) for (int u = 0; u < 2; u++) { int f = cell_at(WAY_EVENT[i].x + u * 16, WAY_EVENT[i].y + v * 16); if (f >= 0 && at[f] == 2 && dist[f] < FAR) { s.x = 0x1008 + f % cols * 16; s.y = 0x1008 + f / cols * 16; here = 1; } }
            if (!here) {
                Spot ch = { FAR, 0, 0 };
                if (near_item(0x33, 0x33, &ch)) { if (!obstacle(ch.x, ch.y, keys)) go(AT_THING, ch, "Open the chest", "Shoot it, a lock is inside"); }
                else if (near_group(G_BLOCK, slot, &m, &nest)) go(AT_ENEMY, m, nest ? "Destroy the nest" : "Beat the monsters", "A lock appears");
                else if (near_group(G_KEY, 0, &m, &nest) || near_group(G_EVENT, 0, &m, &nest) || near_enemy(px, py, &m)) go(AT_ENEMY, m, nest ? "Destroy the nest" : "Beat the monsters", "Then the way goes on");
                else go(AT_THING, s, goal, "Go to the red dot");
                return 1;
            }
        }
        if (!obstacle(s.x, s.y, keys)) { if (!keys) need_key = 1; go(AT_THING, s, "Open the lock", keys ? "Walk into it, you have a key" : "It needs a key"); }
        return 1;
    }
    if (be < 0) {                                                  // no way on yet: a fight, or something that is still moving
        Spot s = { FAR, 0, 0 }; int nest = 0;
        if (near_group(G_EVENT, 0, &s, &nest) || near_group(G_KEY, 0, &s, &nest)) go(AT_ENEMY, s, nest ? "Destroy the nest" : "Beat the monsters", "Then the way goes on");
        else {                                                     // a corner that leads nowhere: out again where only one door can be reached
            int n = 0, only = 0; for (int i = first; i < last; i++) if (!shut(i) && exit_dist(WAY_EXIT[i].x, WAY_EXIT[i].y) < FAR) { n++; only = i; }
            if (n == 1) leave(only, keys); else say(goal, "");
        }
        return 1;
    }
    leave(be, keys); return 1;
}
static int fetch(int keys) {                                       // a key from this side of the locks
    Spot s = { FAR, 0, 0 }; int nest = 0, c0 = start;
    for (int c = 0; c < cols * rows; c++) lock_of[c] = at[c] == 2;
    for (int c = 0; c < cols * rows; c++) if (at[c] == 2) bars_of(c, 2, number);
    opened = 0; planning = 1; search(c0); planning = 0;
    int k = near_item(0, 0x32, &s), g = near_group(G_KEY, 0, &s, &nest);
    if (!k && !g) return 0;
    if (obstacle(s.x, s.y, keys)) return 1;
    if (g) go(AT_ENEMY, s, nest ? "Destroy the nest for a key" : "Beat the monsters for a key", "It opens a lock on the way"); else go(AT_THING, s, "Get the key", "It opens a lock on the way");
    return 1;
}
static int plan_end(int px, int py, int keys) {                    // the first thing of the finished plan
    if (P.best >= FAR) return 0;
    clear(); opened = 0; planning = 1; search(P.from); planning = 0;
    if (!P.step) { leave(P.exit, keys); return 1; }
    if (P.step > NP) {
        int k = P.step - 1 - NP; Spot s = P.key[k];
        if (!obstacle(s.x, s.y, keys)) go(P.nest[k] ? AT_ENEMY : AT_THING, s, P.nest[k] ? "Destroy the nest for a key" : "Get the key", "It opens a lock on the way");
        return 1;
    }
    int b = -1, bc = 0;                                            // the side of the lock that can be reached
    for (int c = 0; c < cols * rows; c++) if (at[c] == 2 && lock_of[c] == P.step) for (int k = 0; k < 4; k++) { int q = side(c, k); if (q >= 0 && dist[q] < FAR && (b < 0 || dist[q] < dist[b])) { b = q; bc = c; } }
    if (b < 0) return 0;
    if (!obstacle(0x1008 + b % cols * 16, 0x1008 + b / cols * 16, keys)) {
        trail_to(0x1008 + b % cols * 16, 0x1008 + b / cols * 16); aim(AT_THING, 0x1008 + bc % cols * 16, 0x1008 + bc / cols * 16, 0);
        say("Open the lock", "Walk into it, you have a key");
    }
    (void)px; (void)py; return 1;
}

const char *way_place(void) {
    static char s[32];
    for (int i = 0; i < 6; i++) { if (area == DUN[i]) { snprintf(s, sizeof s, "Dungeon %d", i + 1); return s; } if (area == BOSS[i]) { snprintf(s, sizeof s, "Dungeon %d: boss", i + 1); return s; } }
    return area == 0 ? "Fields" : area == 14 ? "Town" : area == 7 ? "Last labyrinth" : area == 15 ? "Last boss" : "Dungeon Explorer";
}
static int changed(void) {
    // no dot when the guide is not sure: no way to the place is known, or a lock without a key
    const char *w = g_way.what; int near = start >= 0 && abs(g_way.x - (0x1008 + start % cols * 16)) + abs(g_way.y - (0x1008 + start / cols * 16)) < 72;
    if (!w[0]) g_way.kind = AT_NONE;
    if (g_way.kind && !g_way.ntrail && !npath && !near && !is_boss() && strcmp(w, "Defeat the guardian")) g_way.kind = AT_NONE;
    if (!strcmp(g_way.where, "It needs a key")) g_way.kind = AT_NONE;
    static uint32_t wh; uint32_t g = 2166136261u; for (const uint8_t *q = (const uint8_t *)&g_way; q < (const uint8_t *)(&g_way + 1); q++) g = (g ^ *q) * 16777619u;
    int c = g != wh; wh = g; return c;
}
int way_poll(int who, int keys) {
    static uint32_t last; static int wait;
    area = (int)r8(0x7408) & 0x7F; room = (int)r8(0x7409);
    cols = (int)r16(0x746A); rows = (int)r16(0x746C);
    static uint32_t since; uint32_t now = S.frame;                 // the number of the room changes long before its things are there
    if (r8(0x745E) != 0xFF) since = now;
    if (!(r8(0x7408) & 0x80) || now - since < 14 || cols < 1 || rows < 1 || cols * rows > N) { int c = g_way.what[0] != 0; memset(&g_way, 0, sizeof g_way); last = 0; return c; }
    unsigned o = r32(0x77BE + (unsigned)who * 4); if (o < 0x19000 || o >= 0x1A000) o = r32(0x6DAE);
    if (o < 0x19000 || o >= 0x1A000) return 0;
    int px = (int)r16(o + 0xDC0), py = (int)r16(o + 0xF00);
    // again when the player stands on another cell, a flag or a key changed, and once a second for all the rest
    uint32_t h = (uint32_t)((px >> 4) | (py >> 4) << 12) ^ (uint32_t)keys << 24 ^ (uint32_t)(area << 8 | room) * 2654435761u ^ r32(0x699A) * 31u ^ r32(0x699E) * 131u ^ r32(0x69A2) * 71u ^ r16(0x698A) * 7919u ^ r32(0x69BA) * 5279u ^ r32(0x69CA) * 40503u;
    static int busy; static uint32_t room_key;
    uint32_t rk = (uint32_t)(area << 8 | room) ^ r32(0x741A) << 16;
    if (rk != room_key) { room_key = rk; busy = 0; last = 0; wait = 6; clear(); }
    wait++;
    if (busy) { if (!plan_step()) return 0; busy = 0; if (!plan_end(px, py, keys)) choose(px, py, keys, 1); return changed(); }
    if (h == last ? wait < 60 : wait < 6) return 0;
    last = h; wait = 0;
    content = room;
    if (area == 1) { unsigned b = r32(0x7400), w = r16(b + (unsigned)room * 2); for (int i = 0; i < 9; i++) if (WAY_SHUFFLE[i] == w) { content = i; break; } }
    if (area == 3 && room == 6 && r8(r32(0x742E) + 9) == 5) content = 7;      // behind the second lock room 7 is shown under the same number
    read_map();
    if (!choose(px, py, keys, 0)) { busy = 1; return 0; }
    if (need_key) { static Way was; was = g_way; need_key = 0; if (!fetch(keys)) { g_way = was; if (area == 3 && content == 6) say("No key is left here", "Leave the dungeon, then come back"); } }
    return changed();
}
#ifndef __3DS__
void info_debug(void) {                                            // for tests/story.py
    printf("%d|%x|%x|%d|%s|%s|%d|", g_way.kind, g_way.x, g_way.y, g_way.dir, g_way.what, g_way.where, cols);
    for (int i = npath - 1; i >= 0; i--) printf("%d ", path[i]);
}
#endif
