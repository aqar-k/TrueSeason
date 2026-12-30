#include "calcite_v1.h"
#include "packs_data.h"

#include <stddef.h>
#include <stdint.h>

size_t strlen(const char *s);
int strcmp(const char *a, const char *b);
int memcmp(const void *a, const void *b, size_t n);
void *memcpy(void *dst, const void *src, size_t n);
void *memset(void *dst, int c, size_t n);
char *strchr(const char *s, int c);
char *strstr(const char *hay, const char *needle);
int snprintf(char *out, size_t cap, const char *fmt, ...);
char *strcpy(char *d, const char *s);

#define SEASON_SPRING 0
#define SEASON_SUMMER 1
#define SEASON_FALL 2
#define SEASON_WINTER 3
#define SEASON_LEN_DEF 7

#define MAX_TORCH 64
#define MAX_DOOR 32
#define MAX_FIRE 96
#define MAX_PLAYER 16

typedef struct {
    int valid;
    uint64_t world;
    int32_t x, y, z;
    uint32_t state;
} SavedBlock;

typedef struct {
    int valid;
    uint64_t world;
    int32_t x, y, z;
    int ttl;
} FireCell;

typedef struct {
    int valid;
    uint64_t player;
    uint64_t um, ul;
    int64_t freeze_ticks;
    int64_t last_blizzard_check;
    int exposed;
} PlayerTrack;

#define MAX_CHUNKS 512
typedef struct {
    int valid;
    uint64_t world;
    int32_t cx, cz;
    int64_t last_seen;
    int stage;
    int melt;
} SimChunk;

typedef struct {
    int loaded;
    int64_t tick;
    uint64_t overworld;
    SimChunk chunks[MAX_CHUNKS];
    int chunk_cursor;
    int chunk_count;
    int64_t last_discover;
    int64_t last_player_discover;
    int64_t season_anchor;      /* offset in days */
    int override;
    int override_season;
    int override_year_day;
    int64_t override_set_tick;
    double virtual_days;
    double timelapse_left;      /* ticks left, or 0 */
    int64_t next_gust;
    int64_t gust_end;
    double gust_strength;
    int64_t next_gale;
    int64_t gale_end;
    int gale_warned;
    int gale_active;
    int64_t next_blizzard;
    int64_t blizzard_end;
    int blizzard_warned;
    int blizzard_active;
    int64_t next_weather_roll;
    double wind_deg;
    double wind_base;
    int wind_locked;
    int dunes_on;
    int dirty;
    int season_len;          /* days per season (seasons.length) */
    int en_freezing;
    int hold;
    int hold_season;
    int hold_ds;
    char gale_name[24];
    char blizzard_name[24];
    int gale_sched;
    int blizzard_sched;
    uint64_t nether;
    /* Cut trunks whose crown falls on the next gust */
    uint64_t pend_world[32];
    int32_t pend_x[32], pend_y[32], pend_z[32];
    int64_t pend_tick[32];
    int pend_valid[32];
    int pend_i;
    /* Ground marks left by fires, for fastest spring regrowth */
    int32_t scorch_x[64], scorch_z[64];
    int64_t scorch_tick[64];
    int scorch_i;
    /* Optional dune area for map makers (radius 0 = whole world) */
    int dune_area;
    int32_t dune_cx, dune_cz, dune_r;

    /* toggles */
    int en_wind, en_torches, en_doors, en_chickens, en_items, en_bushes, en_trees, en_flight, en_ice, en_gales;
    int en_seasons, en_snow, en_roofs, en_blizzards, en_avalanches, en_floods, en_fires;
    int en_temperature, en_thermals, en_mobs;
    int cur_season, cur_ds, cur_yd;
    int64_t cur_day;
    int weather_phase_end;
    int weather_rain_phase;
    int weather_season;

    SavedBlock torches[MAX_TORCH];
    int torch_count;
    SavedBlock doors[MAX_DOOR];
    int door_count;
    FireCell fires[MAX_FIRE];
    PlayerTrack players[MAX_PLAYER];

    uint32_t air, snow1, snow2, snow3, snow4, snow5, snow6, snow7, snow8;
    uint32_t snow_block, ice, water, torch_state, soul_torch, wall_torch;
    uint32_t dead_bush, short_grass, tall_grass, short_dry, tall_dry, fire_state;
    uint32_t leaf_litter, sand, sandstone, glass, copper, glass_state;
    uint64_t item_kind, chicken_kind, skeleton_kind, stray_kind, zombie_kind, husk_kind, cow_kind;
    uint64_t particle_smoke, particle_snow, particle_leaf, particle_gust;
    uint64_t sound_bell, sound_wind, sound_ice, sound_thunder;
    int states_ready;
    int packs_ok;           /* bit per published pack */
    int packs_tries;
    int64_t changes;
} State;

static State g;

static void publish_packs(uint64_t ctx);
static void send_pack_offer(uint64_t ctx, uint64_t player, int season);

static double d_abs(double x) { return x < 0 ? -x : x; }
static double d_fmod(double x, double y) {
    if (y == 0) return 0;
    int neg = x < 0;
    double a = neg ? -x : x;
    double b = y < 0 ? -y : y;
    while (a >= b) a -= b;
    return neg ? -a : a;
}
static double d_sqrt(double x) {
    if (x <= 0) return 0;
    double g = x > 1 ? x : 1;
    for (int i = 0; i < 24; i++) g = 0.5 * (g + x / g);
    return g;
}
static double d_sin(double x) {
    const double PI = 3.14159265358979323846;
    const double TWO = 6.28318530717958647692;
    while (x > PI) x -= TWO;
    while (x < -PI) x += TWO;
    double x2 = x * x;
    return x - x * x2 / 6.0 + x * x2 * x2 / 120.0 - x * x2 * x2 * x2 / 5040.0;
}
static double d_cos(double x) {
    const double PI = 3.14159265358979323846;
    return d_sin(x + PI * 0.5);
}

static void logmsg(uint64_t ctx, uint32_t level, const char *msg) {
    calcite_v1_log(ctx, level, (const uint8_t *)msg, strlen(msg));
}

#ifdef RC_SIM_PROBE
#define RCDBG(tag) do { if (g.timelapse_left > 0) { char rc_p[4]; char rc_m[96]; int rc_v=(int)(uintptr_t)(const void *)rc_p; snprintf(rc_m,sizeof(rc_m),"RCDBG %s tick=%d sp=%d",(tag),(int)g.tick,rc_v); calcite_v1_log(ctx, CALCITE_V1_LOG_LEVEL_INFO,(const uint8_t*)rc_m,strlen(rc_m)); } } while (0)
#else
#define RCDBG(tag) ((void)0)
#endif

/* ---------- mini NBT ---------- */

typedef struct { const uint8_t *p, *end; int err; } NR;
static uint16_t nu16(NR *r) { if (r->err || r->end - r->p < 2) { r->err = 1; return 0; } uint16_t v = ((uint16_t)r->p[0] << 8) | r->p[1]; r->p += 2; return v; }
static uint32_t nu32(NR *r) { if (r->err || r->end - r->p < 4) { r->err = 1; return 0; } uint32_t v = ((uint32_t)r->p[0] << 24) | ((uint32_t)r->p[1] << 16) | ((uint32_t)r->p[2] << 8) | r->p[3]; r->p += 4; return v; }
static uint64_t nu64(NR *r) { uint64_t hi = nu32(r), lo = nu32(r); return (hi << 32) | lo; }
static int nskip_str(NR *r) { uint16_t n = nu16(r); if (r->err || (size_t)(r->end - r->p) < n) { r->err = 1; return 0; } r->p += n; return 1; }
static int nskip(NR *r, uint8_t t, int depth) {
    if (r->err || depth > 48) { r->err = 1; return 0; }
    switch (t) {
        case 1: if (r->end - r->p < 1) { r->err = 1; return 0; } r->p += 1; return 1;
        case 2: if (r->end - r->p < 2) { r->err = 1; return 0; } r->p += 2; return 1;
        case 3: case 5: if (r->end - r->p < 4) { r->err = 1; return 0; } r->p += 4; return 1;
        case 4: case 6: if (r->end - r->p < 8) { r->err = 1; return 0; } r->p += 8; return 1;
        case 7: { uint32_t n = nu32(r); if (r->err || (size_t)(r->end - r->p) < n) { r->err = 1; return 0; } r->p += n; return 1; }
        case 8: return nskip_str(r);
        case 9: { if (r->end - r->p < 1) { r->err = 1; return 0; } uint8_t e = *r->p++; uint32_t n = nu32(r); if (r->err) return 0; for (uint32_t i = 0; i < n; i++) if (!nskip(r, e, depth + 1)) return 0; return 1; }
        case 10: { for (;;) { if (r->end - r->p < 1) { r->err = 1; return 0; } uint8_t it = *r->p++; if (!it) return 1; if (!nskip_str(r) || !nskip(r, it, depth + 1)) return 0; } }
        case 11: { uint32_t n = nu32(r); if (r->err || (size_t)(r->end - r->p) / 4 < n) { r->err = 1; return 0; } r->p += (size_t)n * 4; return 1; }
        case 12: { uint32_t n = nu32(r); if (r->err || (size_t)(r->end - r->p) / 8 < n) { r->err = 1; return 0; } r->p += (size_t)n * 8; return 1; }
        default: r->err = 1; return 0;
    }
}
static int nread_str(NR *r, char *out, size_t cap) {
    uint16_t n = nu16(r);
    if (r->err || (size_t)(r->end - r->p) < n) { r->err = 1; return 0; }
    size_t cp = n < cap - 1 ? n : cap - 1;
    if (cap) { memcpy(out, r->p, cp); out[cp] = 0; }
    r->p += n;
    return 1;
}
static int name_is(const uint8_t *n, uint16_t l, const char *w) { return l == strlen(w) && memcmp(n, w, l) == 0; }

typedef struct { uint8_t *p; size_t cap, len; int err; } NW;
static void wu8(NW *w, uint8_t v) { if (w->err || w->len + 1 > w->cap) { w->err = 1; return; } w->p[w->len++] = v; }
static void wu16(NW *w, uint16_t v) { if (w->err || w->len + 2 > w->cap) { w->err = 1; return; } w->p[w->len++] = (uint8_t)(v >> 8); w->p[w->len++] = (uint8_t)v; }
static void wu32(NW *w, uint32_t v) { if (w->err || w->len + 4 > w->cap) { w->err = 1; return; } w->p[w->len++] = (uint8_t)(v >> 24); w->p[w->len++] = (uint8_t)(v >> 16); w->p[w->len++] = (uint8_t)(v >> 8); w->p[w->len++] = (uint8_t)v; }
static void wbytes(NW *w, const void *d, size_t n) { if (w->err || w->len + n > w->cap) { w->err = 1; return; } memcpy(w->p + w->len, d, n); w->len += n; }
static void wstr(NW *w, const char *s) { size_t n = strlen(s); wu16(w, (uint16_t)n); wbytes(w, s, n); }
static void nbt_byte(NW *w, const char *k, int8_t v) { wu8(w, 1); wstr(w, k); wu8(w, (uint8_t)v); }
static void nbt_double(NW *w, const char *k, double v) { wu8(w, 6); wstr(w, k); uint64_t u; memcpy(&u, &v, 8); uint64_t hi = u >> 32, lo = u & 0xffffffffu; wu32(w, (uint32_t)hi); wu32(w, (uint32_t)lo); }
static void nbt_long(NW *w, const char *k, int64_t v) { wu8(w, 4); wstr(w, k); uint64_t u = (uint64_t)v; wu32(w, (uint32_t)(u >> 32)); wu32(w, (uint32_t)u); }

/* ---------- text / commands ---------- */

static void reply_markup(uint64_t ctx, const char *markup, int failure) {
    static uint8_t text[2048];
    int len = calcite_v1_text_parse(ctx, (const uint8_t *)markup, strlen(markup), text, sizeof(text));
    if (len < 0 || (size_t)len > sizeof(text)) return;
    calcite_v1_command_reply(ctx, text, (size_t)len, failure ? 1u : 0u);
}
static void send_actionbar(uint64_t ctx, uint64_t player, const char *markup) {
    static uint8_t text[2048];
    int len = calcite_v1_text_parse(ctx, (const uint8_t *)markup, strlen(markup), text, sizeof(text));
    if (len < 0 || (size_t)len > sizeof(text)) return;
    calcite_v1_player_send(ctx, player, text, (size_t)len, 1u);
}

static int build_cmd_spec(uint8_t *buf, size_t cap, size_t *out, const char *cmdname) {
    NW w = { buf, cap, 0, 0 };
    wu8(&w, 10);
    wu8(&w, 9); wstr(&w, "path"); wu8(&w, 8); wu32(&w, 1); wstr(&w, cmdname);
    wu8(&w, 9); wstr(&w, "args"); wu8(&w, 10); wu32(&w, 1);
      wu8(&w, 8); wstr(&w, "name"); wstr(&w, "args");
      wu8(&w, 8); wstr(&w, "parser"); wstr(&w, "greedy_string");
      wu8(&w, 0);
    wu8(&w, 3); wstr(&w, "optional_from"); wu32(&w, 0);
    wu8(&w, 8); wstr(&w, "scope"); wstr(&w, "global");
    wu8(&w, 8); wstr(&w, "permission"); wstr(&w, "trueseason.use");
    wu8(&w, 1); wstr(&w, "console"); wu8(&w, 1);
    wu8(&w, 0);
    if (w.err) return -1;
    *out = w.len;
    return 0;
}

static int read_cmd(uint64_t ctx, uint64_t *sender, char *args, size_t cap) {
    static uint8_t buf[4096];
    *sender = 0;
    if (cap) args[0] = 0;
    int len = calcite_v1_invocation_input(ctx, buf, sizeof(buf));
    if (len <= 0 || (size_t)len > sizeof(buf)) return 0;
    NR r = { buf, buf + len, 0 };
    if (r.end - r.p < 1 || *r.p++ != 10) return 0;
    char skind[16] = {0};
    uint64_t player = 0;
    while (!r.err) {
        if (r.end - r.p < 1) break;
        uint8_t tag = *r.p++;
        if (!tag) break;
        uint16_t nl = nu16(&r);
        if (r.err || (size_t)(r.end - r.p) < nl) break;
        const uint8_t *name = r.p; r.p += nl;
        if (tag == 8 && name_is(name, nl, "sender")) nread_str(&r, skind, sizeof(skind));
        else if (tag == 4 && name_is(name, nl, "player")) player = nu64(&r);
        else if (tag == 10 && name_is(name, nl, "args")) {
            while (!r.err) {
                if (r.end - r.p < 1) break;
                uint8_t at = *r.p++;
                if (!at) break;
                uint16_t al = nu16(&r);
                if (r.err || (size_t)(r.end - r.p) < al) break;
                const uint8_t *an = r.p; r.p += al;
                if (at == 8 && name_is(an, al, "args")) nread_str(&r, args, cap);
                else if (!nskip(&r, at, 1)) break;
            }
        } else if (!nskip(&r, tag, 1)) break;
    }
    if (strcmp(skind, "player") == 0) *sender = player;
    return 1;
}

/* ---------- state / helpers ---------- */

static int ends_with(const char *s, const char *suf) {
    size_t a = strlen(s), b = strlen(suf);
    return a >= b && strcmp(s + a - b, suf) == 0;
}
static int starts_with(const char *s, const char *pre) {
    size_t n = strlen(pre);
    return memcmp(s, pre, n) == 0;
}
static const char *base_name(const char *full) {
    const char *c = strchr(full, ':');
    return c ? c + 1 : full;
}
static void state_base(const char *full, char *base, size_t cap) {
    const char *b = base_name(full);
    size_t i = 0;
    while (b[i] && b[i] != '[' && i + 1 < cap) { base[i] = b[i]; i++; }
    base[i] = 0;
}
static int get_state_name(uint64_t ctx, uint32_t state, char *buf, size_t cap) {
    int n = calcite_v1_block_state_name(ctx, state, (uint8_t *)buf, cap - 1);
    if (n <= 0 || (size_t)n >= cap) return 0;
    buf[n] = 0;
    return 1;
}
static int is_air_base(const char *b) { return strcmp(b, "air") == 0 || strcmp(b, "cave_air") == 0 || strcmp(b, "void_air") == 0; }
static int is_water_base(const char *b) { return strcmp(b, "water") == 0 || strcmp(b, "flowing_water") == 0; }
static int is_ice_base(const char *b) { return strcmp(b, "ice") == 0 || strcmp(b, "frosted_ice") == 0 || strcmp(b, "packed_ice") == 0 || strcmp(b, "blue_ice") == 0; }
static int is_leaf_base(const char *b) { return ends_with(b, "_leaves"); }
static int is_log_base(const char *b) { return ends_with(b, "_log") || ends_with(b, "_wood") || ends_with(b, "_stem") || ends_with(b, "_hyphae"); }
static int is_torch_base(const char *b) { return strcmp(b, "torch") == 0 || strcmp(b, "wall_torch") == 0 || strcmp(b, "soul_torch") == 0 || strcmp(b, "soul_wall_torch") == 0 || strcmp(b, "redstone_torch") == 0 || strcmp(b, "redstone_wall_torch") == 0; }
static int is_lantern_base(const char *b) { return strcmp(b, "lantern") == 0 || strcmp(b, "soul_lantern") == 0; }
static int is_heat_base(const char *b) {
    return strcmp(b, "lava") == 0 || strcmp(b, "magma_block") == 0 ||
        strcmp(b, "campfire") == 0 || strcmp(b, "soul_campfire") == 0 ||
        strcmp(b, "furnace") == 0 || strcmp(b, "blast_furnace") == 0 || strcmp(b, "smoker") == 0 ||
        strcmp(b, "torch") == 0 || strcmp(b, "wall_torch") == 0 || strcmp(b, "soul_torch") == 0 ||
        strcmp(b, "soul_wall_torch") == 0 || is_lantern_base(b);
}
static int is_copper_base(const char *b) { return strstr(b, "copper") != NULL; }
static int is_snow_layer_base(const char *b) { return strcmp(b, "snow") == 0; }
static int is_solid_ground_base(const char *b) {
    if (is_air_base(b) || is_water_base(b) || b[0] == 0) return 0;
    if (strcmp(b, "snow") == 0 || strcmp(b, "short_grass") == 0 || strcmp(b, "tall_grass") == 0 ||
        strcmp(b, "fern") == 0 || strcmp(b, "dead_bush") == 0) return 0;
    return 1;
}

static int get_block(uint64_t ctx, uint64_t world, int32_t x, int32_t y, int32_t z, uint32_t *out) {
    CalciteV1BlockPos p = { x, y, z };
    return calcite_v1_block_get(ctx, world, (const uint8_t *)&p, sizeof(p), out);
}
static int set_block(uint64_t ctx, uint64_t world, int32_t x, int32_t y, int32_t z, uint32_t state, uint32_t flags) {
    CalciteV1BlockPos p = { x, y, z };
    int rc = calcite_v1_block_set(ctx, world, (const uint8_t *)&p, sizeof(p), state, flags);
    if (rc >= 0) g.changes++;
    return rc;
}
static int resolve_state(uint64_t ctx, const char *name, uint32_t *out) {
    uint32_t v = 0;
    if (calcite_v1_block_state_resolve(ctx, (const uint8_t *)name, strlen(name), &v) < 0) return 0;
    *out = v;
    return 1;
}
static uint64_t resolve_id(uint64_t ctx, uint32_t reg, const char *name) {
    uint64_t h = 0;
    if (calcite_v1_id_resolve(ctx, reg, (const uint8_t *)name, strlen(name), &h) < 0) return 0;
    return h;
}
static uint64_t player_entity_handle(uint64_t ctx, uint64_t player) {
    uint64_t e = 0;
    if (calcite_v1_player_entity(ctx, player, &e) < 0) return 0;
    return e;
}
static uint64_t rand_u64(uint64_t ctx) { uint64_t r = 0; calcite_v1_random_u64(ctx, &r); return r; }
static int rand_chance(uint64_t ctx, int one_in) {
    if (one_in <= 1) return 1;
    return (int)(rand_u64(ctx) % (uint64_t)one_in) == 0;
}

static void vec_to_wind(double deg, double *wx, double *wz) {
    /* 0 = north (-z), 90 = east (+x), 180 = south (+z), 270 = west (-x) */
    const double pi = 3.14159265358979323846;
    double rad = deg * pi / 180.0;
    *wx = d_sin(rad);
    *wz = -d_cos(rad);
}

static int season_len(void) { return g.season_len > 0 ? g.season_len : SEASON_LEN_DEF; }
static int year_days(void) { return season_len() * 4; }

static double season_float_day(uint64_t ctx, int64_t day) {
    (void)ctx;
    return (double)day + g.virtual_days + (double)g.season_anchor;
}
static int current_season(uint64_t ctx, int64_t day, int *day_of_season, int *day_in_year) {
    int yd;
    if (g.hold) {
        if (day_in_year) *day_in_year = g.hold_season * season_len() + g.hold_ds;
        if (day_of_season) *day_of_season = g.hold_ds;
        return g.hold_season;
    }
    if (g.override) {
        int64_t d = day - g.override_set_tick;
        yd = (int)((g.override_year_day + d) % year_days());
        if (yd < 0) yd += year_days();
    } else {
        double total_days = season_float_day(ctx, day);
        int64_t ti = (int64_t)total_days;
        if ((double)ti > total_days) ti--;
        yd = (int)((ti % year_days() + year_days()) % year_days());
    }
    if (day_in_year) *day_in_year = yd;
    int season = yd / season_len();
    if (season < 0) season = 0;
    if (season > 3) season = 3;
    if (day_of_season) *day_of_season = yd % season_len();
    return season;
}
static const char *season_name(int s) {
    if (s == SEASON_SPRING) return "Spring";
    if (s == SEASON_SUMMER) return "Summer";
    if (s == SEASON_FALL) return "Fall";
    return "Winter";
}
static const char *wind_name(double deg) {
    int d = (int)((deg / 45.0) + 0.5);
    d = (d % 8 + 8) % 8;
    static const char *names[8] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
    return names[d];
}
static double current_wind_strength(uint64_t ctx) {
    if (!g.en_wind) return 0.0;
    double s = g.wind_base;
    if (g.gale_active) s = 1.0;
    else if (g.tick < g.gust_end && g.gust_strength > s) s = g.gust_strength;
    /* tiny breathing ripple */
    double phase = (double)(g.tick % 240) / 240.0;
    double ripple = 0.08 * d_sin(phase * 6.2831853);
    s += ripple;
    if (s < 0.02) s = 0.02;
    (void)ctx;
    return s;
}

static double ambient_temperature(int season, int day_phase, double y, int blizzard, int raining) {
    double t;
    if (season == SEASON_SPRING) t = 12.0;
    else if (season == SEASON_SUMMER) t = 27.0;
    else if (season == SEASON_FALL) t = 10.0;
    else t = -2.0;
    t -= (y - 64.0) * 0.012;
    if (day_phase == 0) t -= 4.0; /* night */
    if (blizzard) t -= 14.0;
    else if (raining) t -= 3.0;
    return t;
}

static int has_sky(uint64_t ctx, uint64_t world, int32_t x, int32_t y, int32_t z) {
    for (int dy = 1; dy <= 14; dy++) {
        uint32_t st = 0;
        if (get_block(ctx, world, x, y + dy, z, &st) < 0) return 1;
        char full[256], b[64];
        if (!get_state_name(ctx, st, full, sizeof(full))) continue;
        state_base(full, b, sizeof(b));
        if (is_air_base(b)) continue;
        if (is_leaf_base(b) || strcmp(b, "glass") == 0 || strcmp(b, "snow") == 0) continue;
        return 0;
    }
    return 1;
}

static int find_surface(uint64_t ctx, uint64_t world, int32_t x, int32_t z, int32_t *out_y) {
    int32_t top = 0;
    if (calcite_v1_world_top_y(ctx, world, x, z, CALCITE_V1_HEIGHTMAP_MOTION_BLOCKING, &top) < 0) return 0;
    *out_y = top;
    return 1;
}

/* Biomes without seasons (jungles, savannas, deserts), told by their surface blocks. */
static int excluded_ground_base(const char *b) {
    if (!b || !b[0]) return 0;
    if (strstr(b, "sand") || strstr(b, "terracotta")) return 1;
    if (strcmp(b, "coarse_dirt") == 0 || strcmp(b, "podzol") == 0) return 1;
    if (strcmp(b, "jungle_log") == 0 || strcmp(b, "acacia_log") == 0) return 1;
    if (strcmp(b, "jungle_leaves") == 0 || strcmp(b, "acacia_leaves") == 0) return 1;
    return 0;
}
static int excluded_column(uint64_t ctx, uint64_t world, int32_t x, int32_t top, int32_t z) {
    RCDBG("excl_enter");
    uint32_t st = 0;
    if (get_block(ctx, world, x, top, z, &st) < 0) return 0;
    char full[200], b[64];
    if (!get_state_name(ctx, st, full, sizeof(full))) return 0;
    state_base(full, b, sizeof(b));
    return excluded_ground_base(b);
}

/* Grass keeps its green near water and in a tree's shade. */
static int near_water_or_shade(uint64_t ctx, uint64_t world, int32_t x, int32_t y, int32_t z) {
    static const int dd[4][2] = { {1,0},{-1,0},{0,1},{0,-1} };
    for (int d = 0; d < 4; d++) {
        for (int dy = -1; dy <= 1; dy++) {
            uint32_t st = 0;
            if (get_block(ctx, world, x + dd[d][0], y + dy, z + dd[d][1], &st) < 0) continue;
            char f[200], b[64];
            if (!get_state_name(ctx, st, f, sizeof(f))) continue;
            state_base(f, b, sizeof(b));
            if (is_water_base(b)) return 1;
        }
    }
    for (int dy = 1; dy <= 3; dy++) {
        uint32_t st = 0;
        if (get_block(ctx, world, x, y + dy, z, &st) < 0) continue;
        char f[200], b[64];
        if (!get_state_name(ctx, st, f, sizeof(f))) continue;
        state_base(f, b, sizeof(b));
        if (is_leaf_base(b) || is_log_base(b)) return 1;
    }
    return 0;
}

static int crop_base(const char *b);
static int replace_prop(const char *full, const char *from, const char *to, char *out, size_t cap);

static int crop_base(const char *b) {
    return strcmp(b, "wheat") == 0 || strcmp(b, "carrots") == 0 || strcmp(b, "potatoes") == 0 ||
           strcmp(b, "beetroots") == 0 || strcmp(b, "nether_wart") == 0 ||
           strcmp(b, "melon_stem") == 0 || strcmp(b, "pumpkin_stem") == 0;
}

/* Age one step up, if the state allows it. */
static void grow_crop_under_roof(uint64_t ctx, uint64_t world, int32_t x, int32_t y, int32_t z, const char *full) {
    const char *ag = strstr(full, "age=");
    if (!ag) return;
    int age = 0;
    ag += 4;
    while (*ag >= '0' && *ag <= '9') { age = age * 10 + (*ag - '0'); ag++; }
    if (age >= 7) return;
    char oldp[24], newp[24], rep[256];
    snprintf(oldp, sizeof(oldp), "age=%d", age);
    snprintf(newp, sizeof(newp), "age=%d", age + 1);
    if (!replace_prop(full, oldp, newp, rep, sizeof(rep))) return;
    uint32_t ns = 0;
    if (!resolve_state(ctx, rep, &ns)) return;
    set_block(ctx, world, x, y, z, ns, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
}

/* Shallow open ponds dry up in summer; deep water is left alone. */
static void evaporate_shallow_pond(uint64_t ctx, uint64_t world, int32_t x, int32_t top, int32_t z) {
    for (int dy = 2; dy >= -2; dy--) {
        int32_t y = top + dy;
        uint32_t st = 0;
        if (get_block(ctx, world, x, y, z, &st) < 0) continue;
        char f[200], b[64];
        if (!get_state_name(ctx, st, f, sizeof(f))) continue;
        state_base(f, b, sizeof(b));
        if (!is_water_base(b)) continue;
        uint32_t up = 0;
        if (get_block(ctx, world, x, y + 1, z, &up) >= 0) {
            char uf[200], ub[64];
            if (get_state_name(ctx, up, uf, sizeof(uf))) {
                state_base(uf, ub, sizeof(ub));
                if (!is_air_base(ub)) return; /* not the open surface */
            }
        }
        int deep = 0;
        for (int k = 1; k <= 2; k++) {
            uint32_t dwn = 0;
            if (get_block(ctx, world, x, y - k, z, &dwn) < 0) break;
            char df[200], db[64];
            if (!get_state_name(ctx, dwn, df, sizeof(df))) break;
            state_base(df, db, sizeof(db));
            if (is_water_base(db)) deep++;
        }
        if (deep >= 2) return;
        set_block(ctx, world, x, y, z, g.air,
                  CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS | CALCITE_V1_BLOCK_UPDATE_SUPPRESS_DROPS);
        return;
    }
}

static void warn_roof_nearby(uint64_t ctx, int32_t x, int32_t y, int32_t z) {
    static uint8_t pbuf[4096];
    int plen = calcite_v1_server_players(ctx, pbuf, sizeof(pbuf));
    if (plen <= 0) return;
    int pcount = plen / (int)sizeof(CalciteV1PlayerInfo);
    double best = 1e9;
    uint64_t who = 0;
    for (int i = 0; i < pcount; i++) {
        const CalciteV1PlayerInfo *pi = (const CalciteV1PlayerInfo *)(pbuf + (size_t)i * sizeof(CalciteV1PlayerInfo));
        double dx = pi->x - (double)x, dy = pi->y - (double)y, dz = pi->z - (double)z;
        double d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < best) { best = d2; who = pi->player; }
    }
    if (who && best <= 28.0 * 28.0) {
        send_actionbar(ctx, who, "<white>A roof nearby holds one more snow layer before it slides!</white>");
    }
}

/* ---------- user config ---------- */

static const char DEFAULT_CONFIG[] =
    "[wind]\n"
    "enabled = true\n"
    "torches = true\n"
    "doors = true\n"
    "chickens = true\n"
    "items = true\n"
    "bushes = true\n"
    "flight = true\n"
    "ice = true\n"
    "trees = true\n"
    "gales = true\n"
    "\n"
    "[seasons]\n"
    "enabled = true\n"
    "length = 7\n"
    "freezing = true\n"
    "snow = true\n"
    "roofs = true\n"
    "blizzards = true\n"
    "avalanches = true\n"
    "floods = true\n"
    "fires = true\n"
    "\n"
    "[seasons.dunes]\n"
    "enabled = false\n"
    "\n"
    "[temperature]\n"
    "enabled = true\n"
    "thermals = true\n"
    "mobs = true\n";

static void set_defaults(void) {
    g.en_wind = 1; g.en_torches = 1; g.en_doors = 1; g.en_chickens = 1; g.en_items = 1;
    g.en_bushes = 1; g.en_trees = 1; g.en_flight = 1; g.en_ice = 1; g.en_gales = 1;
    g.en_seasons = 1; g.en_snow = 1; g.en_roofs = 1; g.en_blizzards = 1; g.en_avalanches = 1;
    g.en_floods = 1; g.en_fires = 1; g.en_temperature = 1; g.en_thermals = 1; g.en_mobs = 1;
    g.dunes_on = 0;
    g.season_len = SEASON_LEN_DEF;
    g.en_freezing = 1;
}

static int parse_toml_value(const char *line, int *bval) {
    const char *eq = strchr(line, '=');
    if (!eq) return 0;
    const char *v = eq + 1;
    while (*v == ' ' || *v == '\t') v++;
    if (starts_with(v, "true")) { *bval = 1; return 1; }
    if (starts_with(v, "false")) { *bval = 0; return 1; }
    return 0;
}
static int parse_int(const char *s, int *out);
static void parse_config(uint64_t ctx) {
    static char buf[8192];
    set_defaults();
    int len = calcite_v1_config_read(ctx, (uint8_t *)buf, sizeof(buf));
    if (len <= 0 || (size_t)len >= sizeof(buf)) return;
    buf[len] = 0;
    char section[64] = "";
    const char *p = buf;
    while (*p) {
        const char *eol = strchr(p, '\n');
        size_t l = eol ? (size_t)(eol - p) : strlen(p);
        char line[160];
        if (l >= sizeof(line)) l = sizeof(line) - 1;
        memcpy(line, p, l); line[l] = 0;
        if (line[0] == '[') {
            char *end = strchr(line, ']');
            if (end) *end = 0;
            size_t n = strlen(line + 1);
            if (n >= sizeof(section)) n = sizeof(section) - 1;
            memcpy(section, line + 1, n); section[n] = 0;
        } else {
            int b = 0;
            if (starts_with(line, "length")) {
                int v = 0;
                const char *eq = strchr(line, '=');
                if (eq && parse_int(eq + 1, &v)) {
                    if (v < 1) v = 1;
                    if (v > 30) v = 30;
                    g.season_len = v;
                }
            } else if (parse_toml_value(line, &b)) {
                if (starts_with(line, "enabled")) {
                    if (strcmp(section, "wind") == 0) g.en_wind = b;
                    else if (strcmp(section, "seasons") == 0) g.en_seasons = b;
                    else if (strcmp(section, "seasons.dunes") == 0) g.dunes_on = b;
                    else if (strcmp(section, "temperature") == 0) g.en_temperature = b;
                } else if (strcmp(section, "wind") == 0) {
                    if (starts_with(line, "torches")) g.en_torches = b;
                    else if (starts_with(line, "doors")) g.en_doors = b;
                    else if (starts_with(line, "chickens")) g.en_chickens = b;
                    else if (starts_with(line, "items")) g.en_items = b;
                    else if (starts_with(line, "bushes")) g.en_bushes = b;
                    else if (starts_with(line, "flight")) g.en_flight = b;
                    else if (starts_with(line, "ice")) g.en_ice = b;
                    else if (starts_with(line, "trees")) g.en_trees = b;
                    else if (starts_with(line, "gales")) g.en_gales = b;
                } else if (strcmp(section, "seasons") == 0) {
                    if (starts_with(line, "freezing")) g.en_freezing = b;
                    else if (starts_with(line, "snow")) g.en_snow = b;
                    else if (starts_with(line, "roofs")) g.en_roofs = b;
                    else if (starts_with(line, "blizzards")) g.en_blizzards = b;
                    else if (starts_with(line, "avalanches")) g.en_avalanches = b;
                    else if (starts_with(line, "floods")) g.en_floods = b;
                    else if (starts_with(line, "fires")) g.en_fires = b;
                } else if (strcmp(section, "temperature") == 0) {
                    if (starts_with(line, "thermals")) g.en_thermals = b;
                    else if (starts_with(line, "mobs")) g.en_mobs = b;
                }
            }
        }
        if (!eol) break;
        p = eol + 1;
    }
}

/* ---------- persistence ---------- */

static void save_state(uint64_t ctx) {
    static uint8_t buf[1024];
    NW w = { buf, sizeof(buf), 0, 0 };
    wu8(&w, 10);
    nbt_double(&w, "wind_deg", g.wind_deg);
    nbt_double(&w, "wind_base", g.wind_base);
    nbt_long(&w, "season_anchor", g.season_anchor);
    nbt_long(&w, "season_len", g.season_len);
    nbt_byte(&w, "dunes_on", (int8_t)g.dunes_on);
    nbt_byte(&w, "en_freezing", (int8_t)g.en_freezing);
    nbt_byte(&w, "en_blizzards", (int8_t)g.en_blizzards);
    nbt_byte(&w, "dune_area", (int8_t)g.dune_area);
    nbt_long(&w, "dune_cx", g.dune_cx);
    nbt_long(&w, "dune_cz", g.dune_cz);
    nbt_long(&w, "dune_r", g.dune_r);
    nbt_byte(&w, "hold", (int8_t)g.hold);
    nbt_byte(&w, "hold_season", (int8_t)g.hold_season);
    nbt_byte(&w, "hold_ds", (int8_t)g.hold_ds);
    nbt_byte(&w, "override", (int8_t)g.override);
    nbt_byte(&w, "override_year_day", (int8_t)g.override_year_day);
    nbt_long(&w, "override_set_tick", g.override_set_tick);
    wu8(&w, 0);
    if (w.err) return;
    calcite_v1_data_write(ctx, CALCITE_V1_DATA_OWNER_GLOBAL, 0, CALCITE_V1_LIFETIME_SAVED,
                          (const uint8_t *)"state", 5, buf, w.len);
    g.dirty = 0;
}

static void load_state(uint64_t ctx) {
    static uint8_t buf[2048];
    int len = calcite_v1_data_read(ctx, CALCITE_V1_DATA_OWNER_GLOBAL, 0, CALCITE_V1_LIFETIME_SAVED,
                                   (const uint8_t *)"state", 5, buf, sizeof(buf));
    if (len <= 0 || (size_t)len > sizeof(buf) || buf[0] != 10) return;
    NR r = { buf + 1, buf + len, 0 };
    int have_override_set = 0;
    while (!r.err) {
        if (r.end - r.p < 1) break;
        uint8_t t = *r.p++;
        if (!t) break;
        uint16_t nl = nu16(&r);
        if (r.err || (size_t)(r.end - r.p) < nl) break;
        const uint8_t *nm = r.p; r.p += nl;
        if (t == 6 && name_is(nm, nl, "wind_deg")) {
            uint64_t hi = nu32(&r), lo = nu32(&r), u = (hi << 32) | lo; memcpy(&g.wind_deg, &u, 8);
        } else if (t == 6 && name_is(nm, nl, "wind_base")) {
            uint64_t hi = nu32(&r), lo = nu32(&r), u = (hi << 32) | lo; memcpy(&g.wind_base, &u, 8);
        } else if (t == 4 && name_is(nm, nl, "season_anchor")) g.season_anchor = (int64_t)nu64(&r);
        else if (t == 4 && name_is(nm, nl, "season_len")) { int64_t v = (int64_t)nu64(&r); if (v >= 1 && v <= 30) g.season_len = (int)v; }
        else if (t == 1 && name_is(nm, nl, "dunes_on")) g.dunes_on = *r.p++;
        else if (t == 1 && name_is(nm, nl, "en_freezing")) g.en_freezing = *r.p++;
        else if (t == 1 && name_is(nm, nl, "en_blizzards")) g.en_blizzards = *r.p++;
        else if (t == 1 && name_is(nm, nl, "dune_area")) g.dune_area = *r.p++;
        else if (t == 4 && name_is(nm, nl, "dune_cx")) g.dune_cx = (int32_t)nu64(&r);
        else if (t == 4 && name_is(nm, nl, "dune_cz")) g.dune_cz = (int32_t)nu64(&r);
        else if (t == 4 && name_is(nm, nl, "dune_r")) g.dune_r = (int32_t)nu64(&r);
        else if (t == 1 && name_is(nm, nl, "hold")) g.hold = *r.p++;
        else if (t == 1 && name_is(nm, nl, "hold_season")) g.hold_season = *r.p++;
        else if (t == 1 && name_is(nm, nl, "hold_ds")) g.hold_ds = *r.p++;
        else if (t == 1 && name_is(nm, nl, "override")) g.override = *r.p++;
        else if (t == 1 && name_is(nm, nl, "override_year_day")) g.override_year_day = *r.p++;
        else if (t == 4 && name_is(nm, nl, "override_set_tick")) { g.override_set_tick = (int64_t)nu64(&r); have_override_set = 1; }
        else if (!nskip(&r, t, 1)) break;
    }
    (void)have_override_set;
}

/* ---------- blocks / init ---------- */

static void find_player_track(uint64_t ctx, uint64_t player, int create) {
    (void)ctx; (void)player; (void)create;
}
static PlayerTrack *player_track(uint64_t ctx, uint64_t player) {
    uint64_t um = 0, ul = 0;
    CalciteV1Uuid u;
    if (calcite_v1_player_uuid(ctx, player, (uint8_t *)&u, sizeof(u)) >= 0) { um = u.most; ul = u.least; }
    for (int i = 0; i < MAX_PLAYER; i++) {
        PlayerTrack *p = &g.players[i];
        if (p->valid && p->um == um && p->ul == ul) return p;
    }
    for (int i = 0; i < MAX_PLAYER; i++) {
        PlayerTrack *p = &g.players[i];
        if (!p->valid) {
            memset(p, 0, sizeof(*p));
            p->valid = 1; p->player = player; p->um = um; p->ul = ul;
            return p;
        }
    }
    return &g.players[0];
}

static void resolve_world_assets(uint64_t ctx) {
    memset(&g.air, 0, 0);
    resolve_state(ctx, "minecraft:air", &g.air);
    resolve_state(ctx, "minecraft:snow[layers=1]", &g.snow1);
    resolve_state(ctx, "minecraft:snow[layers=2]", &g.snow2);
    resolve_state(ctx, "minecraft:snow[layers=3]", &g.snow3);
    resolve_state(ctx, "minecraft:snow[layers=4]", &g.snow4);
    resolve_state(ctx, "minecraft:snow[layers=5]", &g.snow5);
    resolve_state(ctx, "minecraft:snow[layers=6]", &g.snow6);
    resolve_state(ctx, "minecraft:snow[layers=7]", &g.snow7);
    resolve_state(ctx, "minecraft:snow[layers=8]", &g.snow8);
    resolve_state(ctx, "minecraft:snow_block", &g.snow_block);
    resolve_state(ctx, "minecraft:ice", &g.ice);
    resolve_state(ctx, "minecraft:water[level=0]", &g.water);
    resolve_state(ctx, "minecraft:torch", &g.torch_state);
    resolve_state(ctx, "minecraft:soul_torch", &g.soul_torch);
    resolve_state(ctx, "minecraft:wall_torch", &g.wall_torch);
    resolve_state(ctx, "minecraft:dead_bush", &g.dead_bush);
    resolve_state(ctx, "minecraft:short_grass", &g.short_grass);
    resolve_state(ctx, "minecraft:tall_grass", &g.tall_grass);
    resolve_state(ctx, "minecraft:short_dry_grass", &g.short_dry);
    resolve_state(ctx, "minecraft:tall_dry_grass", &g.tall_dry);
    resolve_state(ctx, "minecraft:fire", &g.fire_state);
    resolve_state(ctx, "minecraft:leaf_litter", &g.leaf_litter);
    resolve_state(ctx, "minecraft:sand", &g.sand);
    resolve_state(ctx, "minecraft:sandstone", &g.sandstone);
    resolve_state(ctx, "minecraft:glass", &g.glass_state);
    resolve_state(ctx, "minecraft:copper_block", &g.copper);
    g.item_kind = resolve_id(ctx, CALCITE_V1_REGISTRY_ENTITY_TYPE, "minecraft:item");
    g.chicken_kind = resolve_id(ctx, CALCITE_V1_REGISTRY_ENTITY_TYPE, "minecraft:chicken");
    g.skeleton_kind = resolve_id(ctx, CALCITE_V1_REGISTRY_ENTITY_TYPE, "minecraft:skeleton");
    g.stray_kind = resolve_id(ctx, CALCITE_V1_REGISTRY_ENTITY_TYPE, "minecraft:stray");
    g.zombie_kind = resolve_id(ctx, CALCITE_V1_REGISTRY_ENTITY_TYPE, "minecraft:zombie");
    g.husk_kind = resolve_id(ctx, CALCITE_V1_REGISTRY_ENTITY_TYPE, "minecraft:husk");
    g.cow_kind = resolve_id(ctx, CALCITE_V1_REGISTRY_ENTITY_TYPE, "minecraft:cow");
    g.particle_smoke = resolve_id(ctx, CALCITE_V1_REGISTRY_PARTICLE_TYPE, "minecraft:campfire_cosy_smoke");
    if (!g.particle_smoke) g.particle_smoke = resolve_id(ctx, CALCITE_V1_REGISTRY_PARTICLE_TYPE, "minecraft:smoke");
    g.particle_snow = resolve_id(ctx, CALCITE_V1_REGISTRY_PARTICLE_TYPE, "minecraft:snowflake");
    g.particle_leaf = resolve_id(ctx, CALCITE_V1_REGISTRY_PARTICLE_TYPE, "minecraft:falling_leaves");
    if (!g.particle_leaf) g.particle_leaf = resolve_id(ctx, CALCITE_V1_REGISTRY_PARTICLE_TYPE, "minecraft:cherry_leaves");
    g.particle_gust = resolve_id(ctx, CALCITE_V1_REGISTRY_PARTICLE_TYPE, "minecraft:small_gust");
    if (!g.particle_gust) g.particle_gust = resolve_id(ctx, CALCITE_V1_REGISTRY_PARTICLE_TYPE, "minecraft:gust");
    g.sound_bell = resolve_id(ctx, CALCITE_V1_REGISTRY_SOUND_EVENT, "minecraft:block.bell.use");
    g.sound_wind = resolve_id(ctx, CALCITE_V1_REGISTRY_SOUND_EVENT, "minecraft:entity.wind_charge.wind_burst");
    g.sound_ice = resolve_id(ctx, CALCITE_V1_REGISTRY_SOUND_EVENT, "minecraft:block.glass.break");
    g.sound_thunder = resolve_id(ctx, CALCITE_V1_REGISTRY_SOUND_EVENT, "minecraft:entity.lightning_bolt.thunder");
    g.states_ready = 1;
}

static uint32_t snow_state_for_layers(int layers) {
    switch (layers) {
        case 1: return g.snow1;
        case 2: return g.snow2;
        case 3: return g.snow3;
        case 4: return g.snow4;
        case 5: return g.snow5;
        case 6: return g.snow6;
        case 7: return g.snow7;
        default: return g.snow8;
    }
}
static int snow_layers(const char *full) {
    const char *p = strstr(full, "layers=");
    if (!p) return 1;
    p += 7;
    int v = 0;
    while (*p >= '0' && *p <= '9') { v = v * 10 + (*p - '0'); p++; }
    return v;
}
static int replace_prop(const char *full, const char *from, const char *to, char *out, size_t cap) {
    const char *hit = strstr(full, from);
    if (!hit) return 0;
    size_t pre = (size_t)(hit - full);
    size_t fl = strlen(from), tl = strlen(to);
    if (pre + tl + strlen(hit + fl) + 1 > cap) return 0;
    memcpy(out, full, pre);
    memcpy(out + pre, to, tl);
    strcpy(out + pre + tl, hit + fl);
    return 1;
}

static void spawn_item_drop(uint64_t ctx, uint64_t world, double x, double y, double z, const char *item_id, int count) {
    if (!g.item_kind) return;
    static uint8_t nbt[256];
    NW w = { nbt, sizeof(nbt), 0, 0 };
    wu8(&w, 10);
    wu8(&w, 10); wstr(&w, "Item");
      wu8(&w, 8); wstr(&w, "id"); wstr(&w, item_id);
      wu8(&w, 3); wstr(&w, "count"); wu32(&w, (uint32_t)count);
      wu8(&w, 0);
    wu8(&w, 1); wstr(&w, "PickupDelay"); wu8(&w, 10);
    wu8(&w, 0);
    if (w.err) return;
    CalciteV1Vec3 at = { x, y, z };
    uint64_t out = 0;
    calcite_v1_entity_spawn(ctx, world, g.item_kind, (const uint8_t *)&at, sizeof(at), nbt, w.len, &out);
}
static void sound_at(uint64_t ctx, uint64_t world, uint64_t sound, double x, double y, double z, float vol, float pitch) {
    if (!sound) return;
    CalciteV1Vec3 at = { x, y, z };
    calcite_v1_world_play_sound(ctx, world, sound, (const uint8_t *)&at, sizeof(at), vol, pitch);
}
static void particles_at(uint64_t ctx, uint64_t world, uint64_t particle, double x, double y, double z, int count) {
    if (!particle) return;
    CalciteV1Vec3 at = { x, y, z };
    CalciteV1Vec3 spread = { 0.5, 0.5, 0.5 };
    calcite_v1_world_particles(ctx, world, particle, (const uint8_t *)&at, sizeof(at),
                               (const uint8_t *)&spread, sizeof(spread), count, 0.02f);
}

/* ---------- player exposure / safety ---------- */

static int inventory_has_leather(uint64_t ctx, uint64_t player) {
    uint64_t inv = 0;
    if (calcite_v1_player_inventory(ctx, player, &inv) < 0) return 0;
    static uint8_t stack[512];
    for (uint32_t s = 36; s <= 40; s++) {
        int n = calcite_v1_inventory_get(ctx, inv, s, stack, sizeof(stack));
        if (n <= 0 || (size_t)n > sizeof(stack)) continue;
        for (int i = 0; i + 8 <= n; i++) {
            if (memcmp(stack + i, "leather_", 8) == 0) return 1;
        }
    }
    return 0;
}

static int near_heat(uint64_t ctx, uint64_t world, int32_t x, int32_t y, int32_t z, int radius) {
    for (int dx = -radius; dx <= radius; dx++) {
        for (int dy = -radius; dy <= radius; dy++) {
            for (int dz = -radius; dz <= radius; dz++) {
                uint32_t st = 0;
                if (get_block(ctx, world, x + dx, y + dy, z + dz, &st) < 0) continue;
                char full[200], b[64];
                if (!get_state_name(ctx, st, full, sizeof(full))) continue;
                state_base(full, b, sizeof(b));
                if (strcmp(b, "lava") == 0 || strcmp(b, "campfire") == 0 || strcmp(b, "soul_campfire") == 0 ||
                    strcmp(b, "furnace") == 0 || strcmp(b, "blast_furnace") == 0 || strcmp(b, "smoker") == 0 ||
                    strcmp(b, "torch") == 0 || strcmp(b, "wall_torch") == 0 || strcmp(b, "soul_torch") == 0 || is_lantern_base(b)) {
                    if (strcmp(b, "furnace") == 0 || strcmp(b, "blast_furnace") == 0 || strcmp(b, "smoker") == 0 ||
                        strcmp(b, "campfire") == 0 || strcmp(b, "soul_campfire") == 0) {
                        if (!strstr(full, "lit=true")) continue;
                    }
                    return 1;
                }
            }
        }
    }
    return 0;
}

static int player_safe_from_storm(uint64_t ctx, const CalciteV1PlayerInfo *pi, uint64_t world) {
    if (!has_sky(ctx, world, (int32_t)pi->x, (int32_t)pi->y + 1, (int32_t)pi->z)) return 1;
    if (near_heat(ctx, world, (int32_t)pi->x, (int32_t)pi->y, (int32_t)pi->z, 3)) return 1;
    if (inventory_has_leather(ctx, pi->player)) return 1;
    return 0;
}

/* ---------- leaf drop / tree cut ---------- */

static void drop_leaves_box(uint64_t ctx, uint64_t world, int32_t cx, int32_t cy, int32_t cz, int radius) {
    int changed = 0;
    for (int dx = -radius; dx <= radius && changed < 120; dx++) {
        for (int dy = -radius; dy <= radius && changed < 120; dy++) {
            for (int dz = -radius; dz <= radius && changed < 120; dz++) {
                uint32_t st = 0;
                if (get_block(ctx, world, cx + dx, cy + dy, cz + dz, &st) < 0) continue;
                char full[200], b[64];
                if (!get_state_name(ctx, st, full, sizeof(full))) continue;
                state_base(full, b, sizeof(b));
                if (!is_leaf_base(b)) continue;
                if (set_block(ctx, world, cx + dx, cy + dy, cz + dz, g.air,
                              CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS | CALCITE_V1_BLOCK_UPDATE_SUPPRESS_DROPS) >= 0) {
                    if (changed < 20) particles_at(ctx, world, g.particle_leaf, cx + dx + 0.5, cy + dy + 0.5, cz + dz + 0.5, 3);
                    changed++;
                }
            }
        }
    }
}

/* ---------- gale effects ---------- */

static void save_torch(uint64_t ctx, uint64_t world, int32_t x, int32_t y, int32_t z, uint32_t state) {
    for (int i = 0; i < g.torch_count; i++) {
        if (g.torches[i].world == world && g.torches[i].x == x && g.torches[i].y == y && g.torches[i].z == z) return;
    }
    if (g.torch_count >= MAX_TORCH) return;
    SavedBlock *s = &g.torches[g.torch_count++];
    s->valid = 1; s->world = world; s->x = x; s->y = y; s->z = z; s->state = state;
}
static void restore_torches(uint64_t ctx) {
    for (int i = 0; i < g.torch_count; i++) {
        SavedBlock *s = &g.torches[i];
        if (!s->valid) continue;
        uint32_t cur = 0;
        get_block(ctx, s->world, s->x, s->y, s->z, &cur);
        char full[200], b[64];
        if (cur && get_state_name(ctx, cur, full, sizeof(full)) && (state_base(full, b, sizeof(b)), is_air_base(b))) {
            set_block(ctx, s->world, s->x, s->y, s->z, s->state,
                      CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
        }
        s->valid = 0;
    }
    g.torch_count = 0;
}
static void save_door(uint64_t ctx, uint64_t world, int32_t x, int32_t y, int32_t z) {
    for (int i = 0; i < g.door_count; i++) {
        if (g.doors[i].world == world && g.doors[i].x == x && g.doors[i].y == y && g.doors[i].z == z) return;
    }
    if (g.door_count >= MAX_DOOR) return;
    SavedBlock *s = &g.doors[g.door_count++];
    s->valid = 1; s->world = world; s->x = x; s->y = y; s->z = z;
}
/* A cut trunk keeps its crown until the next gust tears it off. */
static void note_pending_leaf_fall(uint64_t world, int32_t x, int32_t y, int32_t z) {
    int i = g.pend_i;
    g.pend_world[i] = world;
    g.pend_x[i] = x; g.pend_y[i] = y; g.pend_z[i] = z;
    g.pend_tick[i] = g.tick;
    g.pend_valid[i] = 1;
    g.pend_i = (i + 1) % 32;
}

static void process_pending_leaf_falls(uint64_t ctx) {
    for (int i = 0; i < 32; i++) {
        if (!g.pend_valid[i]) continue;
        g.pend_valid[i] = 0;
        if (g.tick - g.pend_tick[i] > 20LL * 120) continue; /* stale after two minutes */
        if (!g.pend_world[i]) continue;
        drop_leaves_box(ctx, g.pend_world[i], g.pend_x[i], g.pend_y[i] + 2, g.pend_z[i], 5);
    }
}

static void close_doors(uint64_t ctx) {
    for (int i = 0; i < g.door_count; i++) {
        SavedBlock *s = &g.doors[i];
        if (!s->valid) continue;
        for (int dy = -1; dy <= 1; dy++) {
            uint32_t cur = 0;
            if (get_block(ctx, s->world, s->x, s->y + dy, s->z, &cur) < 0) continue;
            char full[200], b[64];
            if (!get_state_name(ctx, cur, full, sizeof(full))) continue;
            state_base(full, b, sizeof(b));
            if (!ends_with(b, "_door")) continue;
            char rep[256]; uint32_t ns = 0;
            if (replace_prop(full, "open=true", "open=false", rep, sizeof(rep)) &&
                resolve_state(ctx, rep, &ns)) {
                set_block(ctx, s->world, s->x, s->y + dy, s->z, ns,
                          CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
            }
        }
        s->valid = 0;
    }
    g.door_count = 0;
}

static void apply_player_wind(uint64_t ctx, const CalciteV1PlayerInfo *pi, double wx, double wz, double strength) {
    uint64_t e = player_entity_handle(ctx, pi->player);
    if (!e) return;
    CalciteV1EntitySnapshot snap;
    if (calcite_v1_entity_snapshot(ctx, e, (uint8_t *)&snap, sizeof(snap)) < 0) return;
    int sneaking = (snap.flags & 2) != 0;
    double accel = 0.0;
    int gliding = 0;
    static uint8_t nbt[8192];
    int nlen = calcite_v1_entity_nbt_read(ctx, e, nbt, sizeof(nbt));
    if (nlen > 0) {
        NR r = { nbt, nbt + nlen, 0 };
        if (r.end - r.p >= 1 && *r.p++ == 10) {
            while (!r.err) {
                if (r.end - r.p < 1) break;
                uint8_t t = *r.p++;
                if (!t) break;
                uint16_t nl = nu16(&r);
                if (r.err || (size_t)(r.end - r.p) < nl) break;
                const uint8_t *nm = r.p; r.p += nl;
                if (t == 1 && name_is(nm, nl, "FallFlying")) { gliding = (*r.p++ != 0); }
                else if (!nskip(&r, t, 1)) break;
            }
        }
    }
    if (gliding && g.en_flight && strength > 0.2) {
        accel = (g.gale_active ? 0.10 : 0.035) * strength;
        /* Flying into the wind gets extra lift/counterforce, letting a gale hold an elytra in place. */
        double dot = snap.vx * wx + snap.vz * wz;
        double facing = snap.yaw * 3.14159265 / 180.0;
        double fx = -d_sin(facing), fz = d_cos(facing);
        if (fx * wx + fz * wz < -0.2) accel *= 1.6;
        (void)dot;
    }
    if (!gliding && g.en_ice && !sneaking) {
        uint32_t below = 0;
        char full[200], b[64];
        if (get_block(ctx, pi->world, (int32_t)pi->x, (int32_t)pi->y - 1, (int32_t)pi->z, &below) >= 0 &&
            get_state_name(ctx, below, full, sizeof(full))) {
            state_base(full, b, sizeof(b));
            if (strcmp(b, "blue_ice") == 0) accel = 0.06 * strength;
            else if ((strcmp(b, "ice") == 0 || strcmp(b, "packed_ice") == 0) && g.gale_active) accel = 0.05 * strength;
        }
    }
    if (accel > 0.0) {
        double vx = snap.vx + wx * accel;
        double vz = snap.vz + wz * accel;
        if (vx > 3.0) vx = 3.0; if (vx < -3.0) vx = -3.0;
        if (vz > 3.0) vz = 3.0; if (vz < -3.0) vz = -3.0;
        CalciteV1Vec3 vel = { vx, snap.vy, vz };
        calcite_v1_entity_set_velocity(ctx, e, (const uint8_t *)&vel, sizeof(vel));
    }
}

static void gale_tick_player(uint64_t ctx, const CalciteV1PlayerInfo *pi, double wx, double wz, double strength) {
    uint64_t world = pi->world;
    int32_t px = (int32_t)pi->x, py = (int32_t)pi->y, pz = (int32_t)pi->z;

    apply_player_wind(ctx, pi, wx, wz, strength);

    /* Exposed surface samples around player */
    int radius = 9;
    int samples = (g.gale_active ? 70 : 25);
    for (int s = 0; s < samples; s++) {
        uint64_t r = rand_u64(ctx);
        int ox = (int)(r % (uint64_t)(radius * 2 + 1)) - radius;
        int oz = (int)((r >> 16) % (uint64_t)(radius * 2 + 1)) - radius;
        int oy = (int)((r >> 32) % 9) - 4;
        int32_t x = px + ox, z = pz + oz, y = py + oy;
        uint32_t st = 0;
        if (get_block(ctx, world, x, y, z, &st) < 0) continue;
        char full[200], b[64];
        if (!get_state_name(ctx, st, full, sizeof(full))) continue;
        state_base(full, b, sizeof(b));

        if (g.en_torches && is_torch_base(b)) {
            if (!has_sky(ctx, world, x, y, z)) continue;
            /* Only torches out in the open are taken by a gale. */
            if (g.gale_active && rand_chance(ctx, 8)) {
                save_torch(ctx, world, x, y, z, st);
                set_block(ctx, world, x, y, z, g.air,
                          CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS | CALCITE_V1_BLOCK_UPDATE_SUPPRESS_DROPS);
                double dx = wx * (2.0 + (double)(rand_u64(ctx) % 3));
                double dz = wz * (2.0 + (double)(rand_u64(ctx) % 3));
                spawn_item_drop(ctx, world, x + 0.5 + dx, y + 0.3, z + 0.5 + dz, "minecraft:torch", 1);
                particles_at(ctx, world, g.particle_gust, x + 0.5, y + 0.5, z + 0.5, 4);
            }
        } else if (g.en_doors && ends_with(b, "_door") && strcmp(b, "iron_door") != 0 && !strstr(b, "copper")) {
            if (strstr(full, "open=false") && g.gale_active && rand_chance(ctx, 6)) {
                if (!has_sky(ctx, world, x, y, z)) continue;
                int lower = strstr(full, "half=lower") != NULL;
                int other_y = y + (lower ? 1 : -1);
                for (int k = 0; k < 2; k++) {
                    int yy = k == 0 ? y : other_y;
                    uint32_t ds = 0;
                    if (get_block(ctx, world, x, yy, z, &ds) < 0) continue;
                    char df[200], db[64], rep[256];
                    if (!get_state_name(ctx, ds, df, sizeof(df))) continue;
                    state_base(df, db, sizeof(db));
                    if (!ends_with(db, "_door") || strcmp(db, "iron_door") == 0) continue;
                    if (replace_prop(df, "open=false", "open=true", rep, sizeof(rep))) {
                        uint32_t ns = 0;
                        if (resolve_state(ctx, rep, &ns)) {
                            set_block(ctx, world, x, yy, z, ns,
                                      CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
                        }
                    }
                }
                save_door(ctx, world, x, lower ? y : other_y, z);
            }
        } else if (strcmp(b, "bell") == 0 && g.gale_active && rand_chance(ctx, 10)) {
            sound_at(ctx, world, g.sound_bell, x + 0.5, y + 0.5, z + 0.5, 1.0f, 1.0f);
        } else if (g.en_bushes && strcmp(b, "dead_bush") == 0 && g.gale_active && rand_chance(ctx, 5)) {
            int32_t nx = x + (wx >= 0 ? 1 : -1), nz = z + (wz >= 0 ? 1 : -1);
            int32_t ny = y;
            uint32_t target = 0;
            if (get_block(ctx, world, nx, ny, nz, &target) >= 0) {
                char tf[200], tb[64];
                if (get_state_name(ctx, target, tf, sizeof(tf)) && (state_base(tf, tb, sizeof(tb)), is_air_base(tb))) {
                    uint32_t below = 0;
                    if (get_block(ctx, world, nx, ny - 1, nz, &below) >= 0) {
                        char bf[200], bb[64];
                        if (get_state_name(ctx, below, bf, sizeof(bf)) && (state_base(bf, bb, sizeof(bb)), bb[0] && !is_air_base(bb))) {
                            set_block(ctx, world, x, y, z, g.air, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS | CALCITE_V1_BLOCK_UPDATE_SUPPRESS_DROPS);
                            set_block(ctx, world, nx, ny, nz, st, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
                            particles_at(ctx, world, g.particle_gust, nx + 0.5, ny + 0.5, nz + 0.5, 2);
                        }
                    }
                }
            }
        } else if ((is_leaf_base(b) || strcmp(b, "short_grass") == 0 || strcmp(b, "tall_grass") == 0) && g.gale_active && rand_chance(ctx, 40)) {
            if (is_leaf_base(b) && has_sky(ctx, world, x, y, z) && g.en_trees) {
                if (set_block(ctx, world, x, y, z, g.air, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS | CALCITE_V1_BLOCK_UPDATE_SUPPRESS_DROPS) >= 0) {
                    particles_at(ctx, world, g.particle_leaf, x + 0.5, y + 0.5, z + 0.5, 4);
                }
            }
        } else if ((ends_with(b, "_fence") || ends_with(b, "_wall") || strcmp(b, "iron_bars") == 0) &&
                   (g.gale_active || g.gust_end > g.tick) && rand_chance(ctx, 25)) {
            /* Drifts and leaf piles gather on the sheltered side of a wall. */
            int32_t nx = x + (wx >= 0.0 ? 1 : -1), nz = z + (wz >= 0.0 ? 1 : -1);
            uint32_t ts = 0;
            if (get_block(ctx, world, nx, y, nz, &ts) < 0) continue;
            char tf[200], tb[64];
            if (!get_state_name(ctx, ts, tf, sizeof(tf))) continue;
            state_base(tf, tb, sizeof(tb));
            if (!is_air_base(tb)) continue;
            uint32_t bs = 0;
            if (get_block(ctx, world, nx, y - 1, nz, &bs) < 0) continue;
            char bf[200], bb[64];
            if (!get_state_name(ctx, bs, bf, sizeof(bf))) continue;
            state_base(bf, bb, sizeof(bb));
            if (is_air_base(bb)) continue;
            if (!has_sky(ctx, world, nx, y + 1, nz)) continue;
            uint32_t pile = 0;
            if (g.cur_season == SEASON_WINTER && g.en_snow && g.snow1) pile = g.snow1;
            else if (g.leaf_litter) pile = g.leaf_litter;
            if (pile && set_block(ctx, world, nx, y, nz, pile, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS) >= 0) {
                particles_at(ctx, world, g.particle_gust, nx + 0.5, y + 0.5, nz + 0.5, 3);
            }
        }
    }

    /* Chickens and loose items caught by a gale. */
    if (g.gale_active && (g.en_chickens || g.en_items)) {
        CalciteV1BlockBox box = {
            (int32_t)(pi->x - 14), (int32_t)(pi->y - 4), (int32_t)(pi->z - 14),
            (int32_t)(pi->x + 14), (int32_t)(pi->y + 14), (int32_t)(pi->z + 14)
        };
        static uint8_t ebuf[8192];
        int n = calcite_v1_entities_in_box(ctx, world, (const uint8_t *)&box, sizeof(box), ebuf, sizeof(ebuf));
        if (n > 0 && (size_t)n <= sizeof(ebuf)) {
            int count = n / (int)sizeof(CalciteV1EntitySnapshot);
            for (int i = 0; i < count; i++) {
                CalciteV1EntitySnapshot *es = (CalciteV1EntitySnapshot *)(ebuf + (size_t)i * sizeof(CalciteV1EntitySnapshot));
                char full[200];
                if (calcite_v1_id_name(ctx, es->kind, (uint8_t *)full, sizeof(full)) < 0) continue;
                if (strcmp(full, "minecraft:item") == 0 &&
                    !has_sky(ctx, world, (int32_t)es->x, (int32_t)es->y + 1, (int32_t)es->z)) continue; /* walls shelter loose items */
                if (strcmp(full, "minecraft:chicken") == 0 || strcmp(full, "minecraft:item") == 0) {
                    int is_chicken = strcmp(full, "minecraft:chicken") == 0;
                    if (is_chicken ? !g.en_chickens : !g.en_items) continue;
                    double add = is_chicken ? 0.16 : 0.22;
                    CalciteV1Vec3 vel = { es->vx + wx * add * strength, es->vy + (es->flags & 1 ? 0.12 : 0.04), es->vz + wz * add * strength };
                    calcite_v1_entity_set_velocity(ctx, es->entity, (const uint8_t *)&vel, sizeof(vel));
                }
            }
        }
    }
}

/* ---------- season / temperature world effects ---------- */

static void melt_snow_at(uint64_t ctx, uint64_t world, int32_t x, int32_t y, int32_t z, uint32_t st, const char *full, const char *b) {
    if (strcmp(b, "snow") == 0) {
        int layers = snow_layers(full);
        if (layers <= 1) {
            set_block(ctx, world, x, y, z, g.air, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS | CALCITE_V1_BLOCK_UPDATE_SUPPRESS_DROPS);
            particles_at(ctx, world, g.particle_smoke, x + 0.5, y + 0.5, z + 0.5, 1);
        } else {
            uint32_t ns = snow_state_for_layers(layers - 1);
            if (ns) set_block(ctx, world, x, y, z, ns, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
        }
    } else if (strcmp(b, "snow_block") == 0) {
        if (g.water) set_block(ctx, world, x, y, z, g.water, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
        else set_block(ctx, world, x, y, z, g.air, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS | CALCITE_V1_BLOCK_UPDATE_SUPPRESS_DROPS);
    }
}

static void heat_tick_player(uint64_t ctx, const CalciteV1PlayerInfo *pi, int season, int blizzard) {
    RCDBG("heat_enter");
    uint64_t world = pi->world;
    int radius = 5;
    int heated = 0;
    /* Find heat sources and melt nearby snow, or conduct through copper. */
    for (int dx = -radius; dx <= radius && heated < 12; dx++) {
        for (int dy = -4; dy <= 4 && heated < 12; dy++) {
            for (int dz = -radius; dz <= radius && heated < 12; dz++) {
                uint32_t st = 0;
                int32_t x = (int32_t)pi->x + dx, y = (int32_t)pi->y + dy, z = (int32_t)pi->z + dz;
                if (get_block(ctx, world, x, y, z, &st) < 0) continue;
                char full[200], b[64];
                if (!get_state_name(ctx, st, full, sizeof(full))) continue;
                state_base(full, b, sizeof(b));
                if (!is_heat_base(b)) continue;
                if ((strcmp(b, "furnace") == 0 || strcmp(b, "blast_furnace") == 0 || strcmp(b, "smoker") == 0 ||
                     strcmp(b, "campfire") == 0 || strcmp(b, "soul_campfire") == 0) && !strstr(full, "lit=true")) continue;
                if (strcmp(b, "lava") == 0) {
                    /* desert sand next to lava turns to glass */
                    static const int dirs[6][3] = { {1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1} };
                    for (int d = 0; d < 6; d++) {
                        uint32_t ns = 0;
                        if (get_block(ctx, world, x + dirs[d][0], y + dirs[d][1], z + dirs[d][2], &ns) < 0) continue;
                        char nf[200], nb[64];
                        if (!get_state_name(ctx, ns, nf, sizeof(nf))) continue;
                        state_base(nf, nb, sizeof(nb));
                        if (strcmp(nb, "sand") == 0 && g.glass_state && rand_chance(ctx, 3)) {
                            set_block(ctx, world, x + dirs[d][0], y + dirs[d][1], z + dirs[d][2], g.glass_state,
                                      CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
                        }
                    }
                }
                /* melt snow around source */
                for (int sx = -2; sx <= 2; sx++) {
                    for (int sz = -2; sz <= 2; sz++) {
                        for (int sy = -1; sy <= 2; sy++) {
                            uint32_t ss = 0;
                            if (get_block(ctx, world, x + sx, y + 1 + sy, z + sz, &ss) < 0) continue;
                            char sf[200], sb[64];
                            if (!get_state_name(ctx, ss, sf, sizeof(sf))) continue;
                            state_base(sf, sb, sizeof(sb));
                            if (strcmp(sb, "snow") == 0 || strcmp(sb, "snow_block") == 0) {
                                /* column straight above a heat source melts roof snow quickly */
                                if (sx == 0 && sz == 0 && sy >= 0) melt_snow_at(ctx, world, x + sx, y + 1 + sy, z + sz, ss, sf, sb);
                                else if (rand_chance(ctx, 3)) melt_snow_at(ctx, world, x + sx, y + 1 + sy, z + sz, ss, sf, sb);
                            }
                        }
                    }
                }
                /* smoke behavior for lit campfires */
                if (strcmp(b, "campfire") == 0 || strcmp(b, "soul_campfire") == 0) {
                    int blocked = 0;
                    for (int yy = 1; yy <= 5; yy++) {
                        uint32_t above = 0;
                        if (get_block(ctx, world, x, y + yy, z, &above) < 0) break;
                        char af[200], ab[64];
                        if (get_state_name(ctx, above, af, sizeof(af))) {
                            state_base(af, ab, sizeof(ab));
                            if (is_air_base(ab)) continue;
                        }
                        blocked = yy;
                        break;
                    }
                    if (blocked >= 2) {
                        particles_at(ctx, world, g.particle_smoke, x + 0.5, y + blocked - 0.2, z + 0.5, 5);
                    } else {
                        particles_at(ctx, world, g.particle_smoke, x + 0.5, y + 1.2, z + 0.5, 2);
                    }
                }
                /* copper conducts heat further (bounded flood) */
                if (strcmp(b, "lava") == 0 || is_lantern_base(b) || is_torch_base(b)) {
                    int32_t qx[40], qy[40], qz[40];
                    int head = 0, tail = 0;
                    qx[tail] = x; qy[tail] = y; qz[tail] = z; tail++;
                    int seen = 0;
                    while (head < tail && seen < 24) {
                        int32_t cx = qx[head], cy = qy[head], cz = qz[head]; head++;
                        static const int dirs2[6][3] = { {1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1} };
                        for (int d = 0; d < 6; d++) {
                            int32_t nx = cx + dirs2[d][0], ny = cy + dirs2[d][1], nz = cz + dirs2[d][2];
                            uint32_t ns = 0;
                            if (get_block(ctx, world, nx, ny, nz, &ns) < 0) continue;
                            char nf[200], nb[64];
                            if (!get_state_name(ctx, ns, nf, sizeof(nf))) continue;
                            state_base(nf, nb, sizeof(nb));
                            if (is_copper_base(nb)) {
                                int dup = 0;
                                for (int k = 0; k < tail; k++) if (qx[k] == nx && qy[k] == ny && qz[k] == nz) { dup = 1; break; }
                                if (!dup && tail < 40) { qx[tail] = nx; qy[tail] = ny; qz[tail] = nz; tail++; }
                                /* melt snow touching this copper */
                                for (int mx = -1; mx <= 1; mx++) for (int mz = -1; mz <= 1; mz++) {
                                    uint32_t ss = 0;
                                    if (get_block(ctx, world, nx + mx, ny + 1, nz + mz, &ss) < 0) continue;
                                    char sf[200], sb[64];
                                    if (!get_state_name(ctx, ss, sf, sizeof(sf))) continue;
                                    state_base(sf, sb, sizeof(sb));
                                    if (strcmp(sb, "snow") == 0 && rand_chance(ctx, 6)) melt_snow_at(ctx, world, nx + mx, ny + 1, nz + mz, ss, sf, sb);
                                }
                                seen++;
                            }
                        }
                    }
                }
                heated++;
            }
        }
    }
}

static void season_tick_player(uint64_t ctx, const CalciteV1PlayerInfo *pi, int season, int day_of_season, int year_day, double wx, double wz, double strength, int blizzard) {
    RCDBG("season_enter");
    uint64_t world = pi->world;
    int32_t px = (int32_t)pi->x, py = (int32_t)pi->y, pz = (int32_t)pi->z;
    int radius = 10;
    int columns = 48;
    int change_budget = 24;

    for (int c = 0; c < columns && change_budget > 0; c++) {
        uint64_t r = rand_u64(ctx);
        int32_t x = px + (int)(r % (uint64_t)(radius * 2 + 1)) - radius;
        int32_t z = pz + (int)((r >> 16) % (uint64_t)(radius * 2 + 1)) - radius;
        int32_t top = 0;
        if (!find_surface(ctx, world, x, z, &top)) continue;
        int32_t y = top - 1;
        if (y < -60 || y > 300) continue;
        uint32_t st = 0;
        if (get_block(ctx, world, x, y, z, &st) < 0) continue;
        char full[200], b[64];
        if (!get_state_name(ctx, st, full, sizeof(full))) continue;
        state_base(full, b, sizeof(b));
        if (excluded_ground_base(b) || excluded_column(ctx, world, x, top, z)) continue; /* no seasons in jungle/savanna/desert */

        if (season == SEASON_WINTER) {
            /* freeze exposed water in winter; magma keeps a strip open */
            if (is_water_base(b) && g.en_ice && g.ice) {
                if (rand_chance(ctx, blizzard ? 2 : 8)) {
                    int magma = 0;
                    for (int d = 1; d <= 6; d++) {
                        uint32_t below = 0;
                        if (get_block(ctx, world, x, y - d, z, &below) < 0) break;
                        char bf[200], bb[64];
                        if (get_state_name(ctx, below, bf, sizeof(bf))) {
                            state_base(bf, bb, sizeof(bb));
                            if (strcmp(bb, "magma_block") == 0 || strcmp(bb, "lava") == 0) { magma = 1; break; }
                        }
                    }
                    int shore = 0;
                    for (int d = 0; d < 4; d++) {
                        static const int dd[4][2] = { {1,0},{-1,0},{0,1},{0,-1} };
                        uint32_t adj = 0;
                        if (get_block(ctx, world, x + dd[d][0], y, z + dd[d][1], &adj) >= 0) {
                            char af[200], ab[64];
                            if (get_state_name(ctx, adj, af, sizeof(af))) {
                                state_base(af, ab, sizeof(ab));
                                if (!is_water_base(ab)) { shore = 1; break; }
                            }
                        }
                    }
                    if (!magma && (shore || blizzard)) {
                        if (set_block(ctx, world, x, y, z, g.ice, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS) >= 0) change_budget--;
                    }
                }
            } else if (g.en_snow && (blizzard ? rand_chance(ctx, 4) : rand_chance(ctx, 35))) {
                /* accumulate snow one layer at a time on exposed surfaces */
                uint32_t above = 0;
                int32_t snow_y = top - 1;
                char ab[64] = "";
                char af[200] = "";
                if (get_block(ctx, world, x, top, z, &above) >= 0 && get_state_name(ctx, above, af, sizeof(af))) {
                    state_base(af, ab, sizeof(ab));
                }
                int snow_here = 0;
                if (is_snow_layer_base(ab)) {
                    snow_y = top;
                    snow_here = 1;
                } else if (is_snow_layer_base(b)) {
                    snow_here = 1;
                }
                uint32_t new_state = 0;
                if (snow_here) {
                    const char *sf = is_snow_layer_base(ab) ? af : full;
                    int layers = snow_layers(sf);
                    if (layers < 8) new_state = snow_state_for_layers(layers + 1);
                    else if (g.snow1) new_state = g.snow1;
                } else if (is_solid_ground_base(b) && g.snow1) {
                    new_state = g.snow1;
                    snow_y = top;
                }
                if (new_state) {
                    if (set_block(ctx, world, x, snow_y, z, new_state, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS) >= 0) change_budget--;
                }
                /* flat roofs break at eight snow layers if a warm roof lacks support */
                if (g.en_roofs && is_snow_layer_base(b) && !blizzard) {
                    int rlayers = snow_layers(full);
                    if (rlayers >= 8 && rand_chance(ctx, 600)) {
                        uint32_t below = 0;
                        if (get_block(ctx, world, x, y - 1, z, &below) >= 0) {
                            char bf[200], bb[64];
                            if (get_state_name(ctx, below, bf, sizeof(bf)) && (state_base(bf, bb, sizeof(bb)), ends_with(bb, "_planks") || ends_with(bb, "_slab"))) {
                                set_block(ctx, world, x, y - 1, z, g.air, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS | CALCITE_V1_BLOCK_UPDATE_SUPPRESS_DROPS);
                                set_block(ctx, world, x, y, z, g.air, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS | CALCITE_V1_BLOCK_UPDATE_SUPPRESS_DROPS);
                                particles_at(ctx, world, g.particle_snow, x + 0.5, y + 0.5, z + 0.5, 8);
                                change_budget -= 2;
                            }
                        }
                    } else if (rlayers == 7 && rand_chance(ctx, 300)) {
                        warn_roof_nearby(ctx, x, y, z);
                    }
                }
            }
            /* Greenhouse: crops under a roof keep growing through winter. */
            if (!has_sky(ctx, world, x, y + 1, z) && rand_chance(ctx, 60)) {
                for (int dy = 1; dy <= 3; dy++) {
                    uint32_t cs = 0;
                    if (get_block(ctx, world, x, y + dy, z, &cs) < 0) break;
                    char cf[200], cb[64];
                    if (!get_state_name(ctx, cs, cf, sizeof(cf))) break;
                    state_base(cf, cb, sizeof(cb));
                    if (is_air_base(cb)) continue;
                    if (crop_base(cb)) grow_crop_under_roof(ctx, world, x, y + dy, z, cf);
                    break;
                }
            }
        } else if (season == SEASON_FALL) {
            if (is_leaf_base(b) && g.en_trees && rand_chance(ctx, 9)) {
                if (has_sky(ctx, world, x, y, z) && set_block(ctx, world, x, y, z, g.air, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS | CALCITE_V1_BLOCK_UPDATE_SUPPRESS_DROPS) >= 0) {
                    particles_at(ctx, world, g.particle_leaf, x + 0.5, y + 0.5, z + 0.5, 2);
                    change_budget--;
                }
            }
        } else if (season == SEASON_SPRING) {
            if (strcmp(b, "snow") == 0) {
                int sunny = has_sky(ctx, world, x, y, z);
                if (rand_chance(ctx, sunny ? 2 : 6)) {
                    if (set_block(ctx, world, x, y, z, g.air, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS | CALCITE_V1_BLOCK_UPDATE_SUPPRESS_DROPS) >= 0) change_budget--;
                }
            } else if (strcmp(b, "snow_block") == 0 && g.en_floods) {
                if (rand_chance(ctx, 3)) {
                    set_block(ctx, world, x, y, z, g.water ? g.water : g.air,
                              CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
                    change_budget--;
                }
            } else if (is_ice_base(b) && g.ice) {
                if (rand_chance(ctx, 4)) {
                    set_block(ctx, world, x, y, z, g.water ? g.water : g.air,
                              CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
                    change_budget--;
                }
            }
        } else if (season == SEASON_SUMMER) {
            if (g.short_dry && (strcmp(b, "short_grass") == 0 || strcmp(b, "fern") == 0) && rand_chance(ctx, 6)) {
                /* grass stays green near water and under trees */
                if (!near_water_or_shade(ctx, world, x, y, z) &&
                    set_block(ctx, world, x, y, z, g.short_dry, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS) >= 0) change_budget--;
            } else if (g.tall_dry && strcmp(b, "tall_grass") == 0 && rand_chance(ctx, 6)) {
                if (!near_water_or_shade(ctx, world, x, y, z) &&
                    set_block(ctx, world, x, y, z, g.tall_dry, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS) >= 0) change_budget--;
            } else if (is_water_base(b) && rand_chance(ctx, 200)) {
                evaporate_shallow_pond(ctx, world, x, top, z);
            }
        }
    }
    (void)day_of_season; (void)year_day; (void)wx; (void)wz; (void)strength;
}

/* ---------- avalanches / burned-ground regrowth ---------- */

/* Snow two or more layers deep slides off a steep, treeless slope. */
static void avalanche_tick(uint64_t ctx, uint64_t world, int32_t x, int32_t z) {
    int32_t top = 0;
    if (!find_surface(ctx, world, x, z, &top)) return;
    int32_t y = top - 1;
    uint32_t st = 0;
    if (get_block(ctx, world, x, y, z, &st) < 0) return;
    char full[200], b[64];
    if (!get_state_name(ctx, st, full, sizeof(full))) return;
    state_base(full, b, sizeof(b));
    if (!is_snow_layer_base(b)) return;
    int layers = snow_layers(full);
    if (layers < 2) return;
    if (!has_sky(ctx, world, x, y, z)) return;
    /* Trees hold the slope: a crown or trunk overhead stops the slide. */
    for (int dy = 1; dy <= 5; dy++) {
        uint32_t ab = 0;
        if (get_block(ctx, world, x, y + dy, z, &ab) < 0) break;
        char af[200], abase[64];
        if (!get_state_name(ctx, ab, af, sizeof(af))) continue;
        state_base(af, abase, sizeof(abase));
        if (is_leaf_base(abase) || is_log_base(abase)) return;
    }
    static const int dd[8][2] = { {1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1} };
    for (int d = 0; d < 8; d++) {
        int32_t nx = x + dd[d][0], nz = z + dd[d][1];
        int32_t ntop = 0;
        if (!find_surface(ctx, world, nx, nz, &ntop)) continue;
        if (top - ntop < 2) continue; /* only a real drop counts */
        uint32_t ds = 0;
        if (get_block(ctx, world, nx, ntop, nz, &ds) < 0) continue;
        char df[200], db[64];
        if (!get_state_name(ctx, ds, df, sizeof(df))) continue;
        state_base(df, db, sizeof(db));
        if (!is_air_base(db) && !is_snow_layer_base(db)) continue;
        if (!has_sky(ctx, world, nx, ntop, nz)) continue;
        if (layers - 1 <= 1) {
            set_block(ctx, world, x, y, z, g.air,
                      CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS | CALCITE_V1_BLOCK_UPDATE_SUPPRESS_DROPS);
        } else {
            uint32_t ns = snow_state_for_layers(layers - 1);
            if (ns) set_block(ctx, world, x, y, z, ns, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
        }
        uint32_t dep = snow_state_for_layers(is_snow_layer_base(db) ? snow_layers(df) + 1 : 1);
        if (dep) set_block(ctx, world, nx, ntop, nz, dep, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
        particles_at(ctx, world, g.particle_snow, x + 0.5, y + 0.5, z + 0.5, 12);
        return;
    }
}

/* Ground a fire burned through grows grass back first in spring. */
static void scorch_regrow(uint64_t ctx, uint64_t world, int32_t cx, int32_t cz) {
    RCDBG("scorch_enter");
    for (int i = 0; i < 64; i++) {
        if (g.scorch_tick[i] == 0) continue;
        if (g.tick - g.scorch_tick[i] > 3LL * 24000) { g.scorch_tick[i] = 0; continue; }
        int32_t sx = g.scorch_x[i], sz = g.scorch_z[i];
        if (d_abs((double)(sx - cx)) > 24.0 || d_abs((double)(sz - cz)) > 24.0) continue;
        int32_t top = 0;
        if (!find_surface(ctx, world, sx, sz, &top)) continue;
        uint32_t st = 0;
        if (get_block(ctx, world, sx, top, sz, &st) < 0) continue;
        char full[200], b[64];
        if (!get_state_name(ctx, st, full, sizeof(full))) continue;
        state_base(full, b, sizeof(b));
        int ground = strcmp(b, "dirt") == 0 || strcmp(b, "grass_block") == 0 || strcmp(b, "coarse_dirt") == 0 ||
                     strcmp(b, "dirt_with_roots") == 0 || strcmp(b, "podzol") == 0;
        if (!ground) continue;
        uint32_t above = 0;
        if (get_block(ctx, world, sx, top + 1, sz, &above) < 0) continue;
        char af[200], ab2[64];
        if (!get_state_name(ctx, above, af, sizeof(af))) continue;
        state_base(af, ab2, sizeof(ab2));
        if (!is_air_base(ab2)) continue;
        if (!rand_chance(ctx, 8)) continue;
        uint32_t plant = (rand_u64(ctx) & 1) ? g.tall_grass : g.short_grass;
        if (!plant) continue;
        set_block(ctx, world, sx, top + 1, sz, plant,
                  CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
    }
}

/* ---------- dunes / drifting snow ---------- */

static void dunes_tick_player(uint64_t ctx, const CalciteV1PlayerInfo *pi, int season, double wx, double wz, double strength) {
    if (!g.dunes_on && !(season == SEASON_WINTER && g.en_snow && g.en_avalanches)) return;
    uint64_t world = pi->world;
    int32_t px = (int32_t)pi->x, pz = (int32_t)pi->z;
    /* Map makers can confine drifting to one area. */
    if (g.dune_area && g.dune_r > 0) {
        int32_t ddx = px - g.dune_cx, ddz = pz - g.dune_cz;
        if (ddx * ddx + ddz * ddz > g.dune_r * g.dune_r) return;
    }
    int radius = 14;
    int windy = g.gale_active || g.gust_end > g.tick;
    int attempts = g.dunes_on ? 30 : 12;
    if (!windy && attempts > 10) attempts = 10;
    /* Grain by grain in calm weather, a shove in gales. */
    int budget = windy ? 6 : 1;
    int stepx = wx >= 0.0 ? 1 : -1;
    int stepz = wz >= 0.0 ? 1 : -1;

    for (int a = 0; a < attempts && budget > 0; a++) {
        uint64_t r = rand_u64(ctx);
        int32_t x = px + (int)(r % (uint64_t)(radius * 2 + 1)) - radius;
        int32_t z = pz + (int)((r >> 16) % (uint64_t)(radius * 2 + 1)) - radius;
        int32_t top = 0;
        if (!find_surface(ctx, world, x, z, &top)) continue;
        int32_t y = top - 1;
        uint32_t st = 0;
        if (get_block(ctx, world, x, y, z, &st) < 0) continue;
        char full[200], b[64];
        if (!get_state_name(ctx, st, full, sizeof(full))) continue;
        state_base(full, b, sizeof(b));

        int is_sand = (strcmp(b, "sand") == 0 || strcmp(b, "red_sand") == 0);
        int is_snow = (strcmp(b, "snow") == 0 || strcmp(b, "snow_block") == 0);
        int snow_winter = (season == SEASON_WINTER && g.en_snow);
        if (g.dunes_on) {
            /* Moving dunes: sand anywhere it lies, snow too when winter runs them. */
            if (!is_sand && !(is_snow && snow_winter)) continue;
        } else {
            if (!is_snow) continue;
        }
        if (!has_sky(ctx, world, x, y + 1, z)) continue;

        /* Find downwind destination 2-4 blocks away; water, fences and obstacles stop the load. */
        int travel = 2 + (int)(rand_u64(ctx) % 3);
        if ((!windy || !g.dunes_on) && travel > 2) travel = 2;
        int32_t tx = x + stepx * travel;
        int32_t tz = z + stepz * travel;
        int blocked = 0;
        for (int k = 1; k <= travel; k++) {
            int32_t mx = x + stepx * k, mz = z + stepz * k;
            int32_t mtop = 0;
            if (!find_surface(ctx, world, mx, mz, &mtop)) { blocked = 1; break; }
            uint32_t ms = 0;
            if (get_block(ctx, world, mx, mtop - 1, mz, &ms) >= 0) {
                char mf[200], mb[64];
                if (get_state_name(ctx, ms, mf, sizeof(mf)) && (state_base(mf, mb, sizeof(mb)),
                    is_water_base(mb) || is_ice_base(mb) ||
                    ends_with(mb, "_fence") || ends_with(mb, "_wall") || strcmp(mb, "iron_bars") == 0)) {
                    blocked = 1; break;
                }
            }
        }
        if (blocked) continue;

        int32_t ttop = 0;
        if (!find_surface(ctx, world, tx, tz, &ttop)) continue;
        uint32_t below = 0;
        if (get_block(ctx, world, tx, ttop - 1, tz, &below) < 0) continue;
        char bf[200], bb[64];
        if (!get_state_name(ctx, below, bf, sizeof(bf))) continue;
        state_base(bf, bb, sizeof(bb));
        if (is_water_base(bb) || is_ice_base(bb)) continue;

        /* Keep rooms clear: only deposit where the destination column is open to the sky. */
        if (!has_sky(ctx, world, tx, ttop, tz)) continue;

        uint32_t deposit = 0;
        if (is_sand) {
            if (ttop - (y + 1) > 15) continue;
            deposit = st;
        } else {
            /* snow: move or pile layers */
            if (strcmp(b, "snow") == 0) {
                int layers = snow_layers(full);
                int tlayers = 1;
                if (strcmp(bb, "snow") == 0) {
                    char tf[200], tb[64];
                    if (get_state_name(ctx, below, tf, sizeof(tf)) && (state_base(tf, tb, sizeof(tb)), 1)) tlayers = snow_layers(tf);
                }
                if (tlayers >= 8) deposit = g.snow1 ? g.snow1 : 0;
                else deposit = snow_state_for_layers(tlayers + 1);
                if (deposit && ttop != y + 1) {
                    /* only drift into adjacent / near-level hollows */
                    if (ttop > y + 2 || ttop < y - 2) deposit = 0;
                }
            } else {
                deposit = g.snow1;
            }
        }
        if (!deposit) continue;
        /* Remove one grain/slab from source, deposit downwind. */
        if (is_sand) {
            uint32_t below_src = 0;
            if (get_block(ctx, world, x, y - 1, z, &below_src) >= 0) {
                char sf[200], sb[64];
                if (get_state_name(ctx, below_src, sf, sizeof(sf))) {
                    state_base(sf, sb, sizeof(sb));
                    if (strcmp(sb, "sand") == 0 || strcmp(sb, "red_sand") == 0 || strcmp(sb, "sandstone") == 0) {
                        set_block(ctx, world, x, y, z, g.air,
                                  CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS | CALCITE_V1_BLOCK_UPDATE_SUPPRESS_DROPS);
                        if (ttop > y + 1) set_block(ctx, world, tx, ttop, tz, deposit, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
                        else set_block(ctx, world, tx, ttop, tz, deposit, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
                        budget--;
                    }
                }
            }
        } else if (strcmp(b, "snow") == 0) {
            int layers = snow_layers(full);
            if (layers <= 1) set_block(ctx, world, x, y, z, g.air, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS | CALCITE_V1_BLOCK_UPDATE_SUPPRESS_DROPS);
            else {
                uint32_t ns = snow_state_for_layers(layers - 1);
                if (ns) set_block(ctx, world, x, y, z, ns, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
            }
            set_block(ctx, world, tx, ttop, tz, deposit, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
            budget--;
        } else if (strcmp(b, "snow_block") == 0) {
            set_block(ctx, world, x, y, z, g.air, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS | CALCITE_V1_BLOCK_UPDATE_SUPPRESS_DROPS);
            set_block(ctx, world, tx, ttop, tz, deposit, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
            budget--;
        }
        (void)strength;
    }
}

/* ---------- summer wildfire ---------- */

/* Fires leave a mark on the ground; burned ground regrows first in spring. */
static void note_scorch(int32_t x, int32_t z) {
    int i = g.scorch_i;
    g.scorch_x[i] = x; g.scorch_z[i] = z; g.scorch_tick[i] = g.tick;
    g.scorch_i = (i + 1) % 64;
}

static void fire_tick(uint64_t ctx, uint64_t world, double wx, double wz) {
    static const int dirs[4][2] = { {1,0},{-1,0},{0,1},{0,-1} };
    for (int i = 0; i < MAX_FIRE; i++) {
        FireCell *f = &g.fires[i];
        if (!f->valid) continue;
        if (f->ttl <= 0) { note_scorch(f->x, f->z); f->valid = 0; continue; }
        f->ttl--;
        uint32_t st = 0;
        if (get_block(ctx, f->world, f->x, f->y, f->z, &st) < 0) { f->valid = 0; continue; }
        /* spread downwind and sideways to dry vegetation only (structures stay safe) */
        int order[4] = { 0, 1, 2, 3 };
        /* sort direction roughly so the downwind neighbor is tried first */
        int mainx = wx >= 0 ? 0 : 1;
        int mainz = wz >= 0 ? 2 : 3;
        order[0] = mainx; order[1] = mainz; order[2] = 1 - mainx; order[3] = 5 - mainz;
        for (int k = 0; k < 4; k++) {
            if (f->ttl % 6 != 0) break;
            int d = order[k];
            int32_t nx = f->x + dirs[d][0], nz = f->z + dirs[d][1];
            for (int dy = -1; dy <= 1; dy++) {
                uint32_t ns = 0;
                if (get_block(ctx, f->world, nx, f->y + dy, nz, &ns) < 0) continue;
                char nf[200], nb[64];
                if (!get_state_name(ctx, ns, nf, sizeof(nf))) continue;
                state_base(nf, nb, sizeof(nb));
                int burnable = strcmp(nb, "short_grass") == 0 || strcmp(nb, "tall_grass") == 0 ||
                    strcmp(nb, "short_dry_grass") == 0 || strcmp(nb, "tall_dry_grass") == 0 ||
                    strcmp(nb, "fern") == 0 || strcmp(nb, "dead_bush") == 0 || is_leaf_base(nb);
                if (!burnable) continue;
                if (g.fire_state) set_block(ctx, f->world, nx, f->y + dy, nz, g.fire_state, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
                else set_block(ctx, f->world, nx, f->y + dy, nz, g.air, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
                int placed = 0;
                for (int j = 0; j < MAX_FIRE; j++) {
                    if (!g.fires[j].valid) {
                        g.fires[j].valid = 1; g.fires[j].world = f->world;
                        g.fires[j].x = nx; g.fires[j].y = f->y + dy; g.fires[j].z = nz; g.fires[j].ttl = 500;
                        placed = 1; break;
                    }
                }
                if (placed) break;
            }
        }
        if (f->ttl % 10 == 0) particles_at(ctx, world, g.particle_smoke, f->x + 0.5, f->y + 0.8, f->z + 0.5, 2);
        /* rain or lack of fuel puts it out */
        if (f->ttl <= 0 && g.fire_state) {};
    }
}

static void ignite_fire(uint64_t ctx, uint64_t world, int32_t x, int32_t y, int32_t z) {
    note_scorch(x, z);
    for (int i = 0; i < MAX_FIRE; i++) {
        if (g.fires[i].valid && g.fires[i].world == world && g.fires[i].x == x && g.fires[i].y == y && g.fires[i].z == z) return;
    }
    for (int i = 0; i < MAX_FIRE; i++) {
        if (!g.fires[i].valid) {
            g.fires[i].valid = 1; g.fires[i].world = world;
            g.fires[i].x = x; g.fires[i].y = y; g.fires[i].z = z; g.fires[i].ttl = 500;
            if (g.fire_state) set_block(ctx, world, x, y, z, g.fire_state, CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
            return;
        }
    }
}

/* A lightning rod nearby takes the hit instead of the dry grass. */
static int lightning_rod_nearby(uint64_t ctx, uint64_t world, int32_t x, int32_t y, int32_t z) {
    for (int dx = -4; dx <= 4; dx++) {
        for (int dz = -4; dz <= 4; dz++) {
            for (int dy = -1; dy <= 8; dy++) {
                uint32_t rs = 0;
                if (get_block(ctx, world, x + dx, y + dy, z + dz, &rs) < 0) continue;
                char rf[200], rb[64];
                if (!get_state_name(ctx, rs, rf, sizeof(rf))) continue;
                state_base(rf, rb, sizeof(rb));
                if (strcmp(rb, "lightning_rod") == 0) return 1;
            }
        }
    }
    return 0;
}

/* ---------- blizzard / temperature / player display ---------- */

static void player_environment_tick(uint64_t ctx, const CalciteV1PlayerInfo *pi, int season, int day_of_season, int blizzard, double wx, double wz, double strength) {
    uint64_t world = pi->world;
    int32_t px = (int32_t)pi->x, py = (int32_t)pi->y, pz = (int32_t)pi->z;

    /* validate standing on ice while sprinting: cracks and gives way */
    if (season == SEASON_WINTER && g.en_ice) {
        uint32_t below = 0;
        char full[200], b[64];
        if (get_block(ctx, world, px, py - 1, pz, &below) >= 0 && get_state_name(ctx, below, full, sizeof(full))) {
            state_base(full, b, sizeof(b));
            if (strcmp(b, "ice") == 0 || strcmp(b, "frosted_ice") == 0) {
                uint64_t e = player_entity_handle(ctx, pi->player);
                CalciteV1EntitySnapshot snap;
                if (e && calcite_v1_entity_snapshot(ctx, e, (uint8_t *)&snap, sizeof(snap)) >= 0 && (snap.flags & 4)) {
                    if (rand_chance(ctx, 30)) {
                        set_block(ctx, world, px, py - 1, pz, g.water ? g.water : g.air,
                                  CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
                        sound_at(ctx, world, g.sound_ice, px + 0.5, py, pz + 0.5, 1.0f, 0.8f);
                        particles_at(ctx, world, g.particle_snow, px + 0.5, py, pz + 0.5, 6);
                    }
                }
            }
        }
    }

    /* hot and cold air thermals for elytra */
    if (g.en_thermals) {
        uint64_t e = player_entity_handle(ctx, pi->player);
        if (e) {
            int gliding = 0;
            static uint8_t nbt[8192];
            int nlen = calcite_v1_entity_nbt_read(ctx, e, nbt, sizeof(nbt));
            if (nlen > 0) {
                NR r = { nbt, nbt + nlen, 0 };
                if (r.end - r.p >= 1 && *r.p++ == 10) {
                    while (!r.err) {
                        if (r.end - r.p < 1) break;
                        uint8_t t = *r.p++;
                        if (!t) break;
                        uint16_t nl = nu16(&r);
                        if (r.err || (size_t)(r.end - r.p) < nl) break;
                        const uint8_t *nm = r.p; r.p += nl;
                        if (t == 1 && name_is(nm, nl, "FallFlying")) { gliding = (*r.p++ != 0); }
                        else if (!nskip(&r, t, 1)) break;
                    }
                }
            }
            if (gliding) {
                CalciteV1EntitySnapshot snap;
                if (calcite_v1_entity_snapshot(ctx, e, (uint8_t *)&snap, sizeof(snap)) >= 0) {
                    int hot = 0, cold = 0;
                    for (int dy = 1; dy <= 10; dy++) {
                        for (int dx = -1; dx <= 1; dx++) for (int dz = -1; dz <= 1; dz++) {
                            uint32_t bs = 0;
                            if (get_block(ctx, world, px + dx, py - dy, pz + dz, &bs) < 0) continue;
                            char bf[200], bb[64];
                            if (!get_state_name(ctx, bs, bf, sizeof(bf))) continue;
                            state_base(bf, bb, sizeof(bb));
                            if (strcmp(bb, "lava") == 0 || strcmp(bb, "magma_block") == 0 || strcmp(bb, "campfire") == 0) hot = 1;
                            if (is_ice_base(bb) || (strcmp(bb, "water") == 0 && season == SEASON_WINTER)) cold = 1;
                        }
                    }
                    double vy = snap.vy;
                    if (hot) vy += 0.08;
                    else if (cold) vy -= 0.03;
                    if (hot || cold) {
                        if (vy > 2.0) vy = 2.0; if (vy < -3.0) vy = -3.0;
                        CalciteV1Vec3 vel = { snap.vx, vy, snap.vz };
                        calcite_v1_entity_set_velocity(ctx, e, (const uint8_t *)&vel, sizeof(vel));
                    }
                }
            }
        }
    }

    /* blizzard exposure damage and faster hunger drain */
    PlayerTrack *tr = player_track(ctx, pi->player);
    tr->player = pi->player;
    int safe = 1;
    if (blizzard && g.en_freezing) {
        safe = player_safe_from_storm(ctx, pi, world);
        if (!safe) {
            tr->freeze_ticks += 40;
            if (tr->freeze_ticks >= 400 && (tr->freeze_ticks % 60) == 0) {
                uint64_t e = player_entity_handle(ctx, pi->player);
                uint64_t freeze = resolve_id(ctx, CALCITE_V1_REGISTRY_DAMAGE_TYPE, "minecraft:freeze");
                if (e && freeze) calcite_v1_entity_damage(ctx, e, 1.0f, freeze, 0);
            }
            if ((tr->freeze_ticks % 80) == 0) {
                CalciteV1FoodStatus food;
                if (calcite_v1_player_food(ctx, pi->player, (uint8_t *)&food, sizeof(food)) >= 0 && food.food > 0) {
                    calcite_v1_player_set_food(ctx, pi->player, food.food - 1, food.saturation * 0.7f);
                }
            }
        } else {
            tr->freeze_ticks = 0;
        }
    } else {
        tr->freeze_ticks = 0;
    }
    tr->exposed = !safe;

    /* compute local temperature and display */
    int day_phase = 0;
    int64_t now = 0; calcite_v1_server_tick(ctx, &now);
    /* time of day from world state */
    CalciteV1WorldState ws;
    int raining = 0;
    double temp = ambient_temperature(season, day_phase, pi->y, blizzard, raining);
    if (calcite_v1_world_state(ctx, world, (uint8_t *)&ws, sizeof(ws)) >= 0) {
        double dayf = (double)(ws.time % (ws.day_length ? ws.day_length : 24000)) / (double)(ws.day_length ? ws.day_length : 24000);
        if (dayf < 0.22 || dayf > 0.78) temp -= 4.0;
        raining = (ws.flags & CALCITE_V1_WORLD_FLAG_RAINING) != 0;
    }
    /* heat sources near player */
    double heat = 0.0;
    for (int dx = -3; dx <= 3; dx++) {
        for (int dz = -3; dz <= 3; dz++) {
            for (int dy = -3; dy <= 4; dy++) {
                uint32_t bs = 0;
                if (get_block(ctx, world, px + dx, py + dy, pz + dz, &bs) < 0) continue;
                char bf[200], bb[64];
                if (!get_state_name(ctx, bs, bf, sizeof(bf))) continue;
                state_base(bf, bb, sizeof(bb));
                double hv = 0.0;
                if (strcmp(bb, "lava") == 0) hv = 90.0;
                else if (strcmp(bb, "magma_block") == 0) hv = 55.0;
                else if (strcmp(bb, "campfire") == 0 || strcmp(bb, "soul_campfire") == 0) { if (!strstr(bf, "lit=true")) continue; hv = 45.0; }
                else if (strcmp(bb, "furnace") == 0 || strcmp(bb, "blast_furnace") == 0 || strcmp(bb, "smoker") == 0) { if (!strstr(bf, "lit=true")) continue; hv = 40.0; }
                else if (is_torch_base(bb)) hv = 24.0;
                else if (is_lantern_base(bb)) hv = 18.0;
                if (hv <= 0.0) continue;
                double dist = d_sqrt((double)(dx * dx + dy * dy + dz * dz));
                double c = hv / (1.0 + dist * dist * 0.7);
                if (dy < 0) c *= 1.35; /* warm air rises */
                else if (dy > 0) c *= 0.65;
                heat += c;
            }
        }
    }
    temp += heat * 0.5;
    if (season == SEASON_WINTER) temp = temp < -30.0 ? -30.0 : temp;
    if (season == SEASON_SUMMER) temp = temp > 60.0 ? 60.0 : temp;

    char line[256];
    char warn[160] = "";
    if (g.blizzard_warned && !blizzard && g.next_blizzard > g.tick) {
        int secs = (int)((g.next_blizzard - g.tick) / 20);
        if (secs <= 60 && secs > 0) snprintf(warn, sizeof(warn), "\n<yellow>Blizzard in %d:%02d", secs / 60, secs % 60);
    } else if (blizzard) {
        if (safe) snprintf(warn, sizeof(warn), "\n<aqua>Blizzard: you are safe here");
        else snprintf(warn, sizeof(warn), "\n<red>You are freezing: find a fire or a roof");
    } else if (g.gale_warned && g.next_gale > g.tick) {
        int secs = (int)((g.next_gale - g.tick) / 20);
        if (secs <= 60 && secs > 0) snprintf(warn, sizeof(warn), "\n<yellow>Gale in %d:%02d", secs / 60, secs % 60);
    }
    if (g.gale_active) {
        snprintf(line, sizeof(line), "<gold>%s<white> day <yellow>%d<white> | <aqua>%dC<white> | <green>Wind %s%s",
                 season_name(season), day_of_season + 1, (int)(temp >= 0 ? temp + 0.5 : temp - 0.5), wind_name(g.wind_deg), warn);
    } else {
        snprintf(line, sizeof(line), "<gold>%s<white> day <yellow>%d<white> | <aqua>%dC<white> | <green>Wind %s%s",
                 season_name(season), day_of_season + 1, (int)(temp >= 0 ? temp + 0.5 : temp - 0.5), wind_name(g.wind_deg), warn);
    }
    send_actionbar(ctx, pi->player, line);
}

/* ---------- mob temperature effects ---------- */

static void mob_tick_player(uint64_t ctx, const CalciteV1PlayerInfo *pi, int season, int blizzard) {
    if (!g.en_mobs || !g.en_temperature) return;
    uint64_t world = pi->world;
    CalciteV1BlockBox box = {
        (int32_t)(pi->x - 16), (int32_t)(pi->y - 6), (int32_t)(pi->z - 16),
        (int32_t)(pi->x + 16), (int32_t)(pi->y + 12), (int32_t)(pi->z + 16)
    };
    static uint8_t ebuf[8192];
    int n = calcite_v1_entities_in_box(ctx, world, (const uint8_t *)&box, sizeof(box), ebuf, sizeof(ebuf));
    if (n <= 0 || (size_t)n > sizeof(ebuf)) return;
    int count = n / (int)sizeof(CalciteV1EntitySnapshot);
    int converted = 0;
    for (int i = 0; i < count && converted < 3; i++) {
        CalciteV1EntitySnapshot *es = (CalciteV1EntitySnapshot *)(ebuf + (size_t)i * sizeof(CalciteV1EntitySnapshot));
        char full[128];
        if (calcite_v1_id_name(ctx, es->kind, (uint8_t *)full, sizeof(full)) < 0) continue;
        int x = (int32_t)es->x, y = (int32_t)es->y, z = (int32_t)es->z;
        if (blizzard && strcmp(full, "minecraft:skeleton") == 0 && has_sky(ctx, world, x, y + 1, z) && rand_chance(ctx, 4)) {
            if (g.stray_kind) {
                CalciteV1Vec3 at = { es->x, es->y, es->z };
                uint64_t ne = 0;
                if (calcite_v1_entity_spawn(ctx, world, g.stray_kind, (const uint8_t *)&at, sizeof(at), (const uint8_t *)"", 0, &ne) >= 0) {
                    calcite_v1_entity_remove(ctx, es->entity);
                    converted++;
                }
            }
        } else if (season == SEASON_SUMMER && strcmp(full, "minecraft:zombie") == 0 && has_sky(ctx, world, x, y + 1, z) && rand_chance(ctx, 8)) {
            if (g.husk_kind) {
                CalciteV1Vec3 at = { es->x, es->y, es->z };
                uint64_t ne = 0;
                if (calcite_v1_entity_spawn(ctx, world, g.husk_kind, (const uint8_t *)&at, sizeof(at), (const uint8_t *)"", 0, &ne) >= 0) {
                    calcite_v1_entity_remove(ctx, es->entity);
                    converted++;
                }
            }
        }
    }
}

/* ---------- weather schedule / global tick ---------- */

static const char *STORM_NAMES[16] = {
    "Astrid", "Boreas", "Dagny", "Eir", "Fjord", "Helga", "Ivar", "Juna",
    "Kelda", "Magni", "Nera", "Orvar", "Saga", "Torvald", "Ulv", "Ymir"
};
static void pick_storm_name(uint64_t ctx, char *out, size_t cap) {
    int n = (int)(sizeof(STORM_NAMES) / sizeof(STORM_NAMES[0]));
    snprintf(out, cap, "%s", STORM_NAMES[rand_u64(ctx) % (uint64_t)n]);
}
static void broadcast_plain(uint64_t ctx, const char *text) {
    /* server_broadcast wants a text component, not a plain string */
    char comp[320];
    snprintf(comp, sizeof(comp), "{\"text\":\"%s\"}", text);
    calcite_v1_server_broadcast(ctx, (const uint8_t *)comp, strlen(comp), (const uint8_t *)"", 0);
}

static void weather_schedule_tick(uint64_t ctx) {
    if (g.next_weather_roll == 0 || g.tick >= g.next_weather_roll) {
        g.next_weather_roll = g.tick + 20 * 600;
    }

    /* gale lifecycle */
    if (g.gale_active && g.tick >= g.gale_end) {
        g.gale_active = 0;
        if (g.gale_name[0]) {
            char msg[96];
            snprintf(msg, sizeof(msg), "The gale %s has passed.", g.gale_name);
            broadcast_plain(ctx, msg);
            g.gale_name[0] = 0;
        }
        close_doors(ctx);
        restore_torches(ctx);
        g.next_gale = g.tick + 20 * 60 * (10 + (int)(rand_u64(ctx) % 14));
        g.gale_warned = 0;
    }
    if (!g.gale_active && g.en_gales && g.next_gale > 0 && g.tick >= g.next_gale) {
        int s = g.cur_season;
        int chance = (s == SEASON_FALL) ? 2 : 4;
        if (g.gale_sched || rand_chance(ctx, chance)) {
            g.gale_sched = 0;
            g.gale_active = 1;
            g.gale_end = g.tick + 20 * (120 + (int)(rand_u64(ctx) % 121));
            if (!g.gale_name[0]) pick_storm_name(ctx, g.gale_name, sizeof(g.gale_name));
            char msg[96];
            snprintf(msg, sizeof(msg), "A gale named %s is hitting the world!", g.gale_name);
            broadcast_plain(ctx, msg);
            process_pending_leaf_falls(ctx);
        } else {
            g.next_gale = g.tick + 20 * 60 * 3;
        }
        g.gale_warned = 0;
    }
    if (!g.gale_active && g.next_gale > g.tick) {
        if (g.next_gale - g.tick <= 20 * 60 && !g.gale_warned) {
            g.gale_warned = 1;
        }
    }

    /* blizzard lifecycle */
    if (g.blizzard_active && g.tick >= g.blizzard_end) {
        g.blizzard_active = 0;
        if (g.blizzard_name[0]) {
            char msg[96];
            snprintf(msg, sizeof(msg), "The blizzard %s has passed.", g.blizzard_name);
            broadcast_plain(ctx, msg);
            g.blizzard_name[0] = 0;
        }
        g.next_blizzard = g.tick + 20 * 60 * 30;
        g.blizzard_warned = 0;
    }
    if (!g.blizzard_active && g.en_blizzards && g.next_blizzard > 0 && g.tick >= g.next_blizzard) {
        if (g.blizzard_sched || (g.cur_season == SEASON_WINTER && rand_chance(ctx, 2))) {
            g.blizzard_sched = 0;
            g.blizzard_active = 1;
            g.blizzard_end = g.tick + 20 * (120 + (int)(rand_u64(ctx) % 121));
            if (!g.blizzard_name[0]) pick_storm_name(ctx, g.blizzard_name, sizeof(g.blizzard_name));
            char msg[96];
            snprintf(msg, sizeof(msg), "A blizzard named %s is hitting the world!", g.blizzard_name);
            broadcast_plain(ctx, msg);
        } else {
            g.next_blizzard = g.tick + 20 * 60 * 10;
        }
        g.blizzard_warned = 0;
    }
    if (!g.blizzard_active && g.next_blizzard > g.tick) {
        if (g.next_blizzard - g.tick <= 20 * 60 && !g.blizzard_warned) g.blizzard_warned = 1;
    }

    if (!g.overworld) return;
    if (g.weather_season != g.cur_season) {
        g.weather_season = g.cur_season;
        g.weather_phase_end = g.tick;
        g.weather_rain_phase = (g.cur_season == SEASON_SPRING) ? 1 : 0;
    }
    int target = 0;
    if (g.cur_season == SEASON_WINTER) {
        target = g.blizzard_active ? 2 : 1; /* snow/rain through winter */
    } else if (g.cur_season == SEASON_SPRING) {
        if (g.tick >= g.weather_phase_end) {
            g.weather_rain_phase = !g.weather_rain_phase;
            g.weather_phase_end = g.tick + 20 * 60 * (g.weather_rain_phase ? 3 : 5);
        }
        target = g.weather_rain_phase ? 1 : 0;
    } else if (g.cur_season == SEASON_SUMMER) {
        target = 0; /* dry summer */
    } else {
        if (g.tick >= g.weather_phase_end) {
            g.weather_rain_phase = !g.weather_rain_phase;
            g.weather_phase_end = g.tick + 20 * 60 * (g.weather_rain_phase ? 2 : 8);
        }
        target = g.weather_rain_phase ? 1 : 0;
    }
    if (g.blizzard_active) target = 2;
    CalciteV1WorldState ws;
    if (calcite_v1_world_state(ctx, g.overworld, (uint8_t *)&ws, sizeof(ws)) >= 0) {
        int cur = (ws.flags & CALCITE_V1_WORLD_FLAG_THUNDERING) ? 2 :
                  ((ws.flags & CALCITE_V1_WORLD_FLAG_RAINING) ? 1 : 0);
        if (cur != target) {
            int32_t dur = 20 * 60 * 10;
            if (target == 2 && g.blizzard_active) dur = (int32_t)(g.blizzard_end - g.tick);
            if (dur < 100) dur = 100;
            calcite_v1_world_set_weather(ctx, g.overworld, target, dur);
        }
    }
}

/* ---------- command handling ---------- */

static int arg_word(const char *args, int index, char *out, size_t cap) {
    const char *p = args;
    int i = 0;
    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        const char *s = p;
        while (*p && *p != ' ' && *p != '\t') p++;
        if (i == index) {
            size_t n = (size_t)(p - s);
            if (n >= cap) n = cap - 1;
            memcpy(out, s, n); out[n] = 0;
            return 1;
        }
        i++;
    }
    if (cap) out[0] = 0;
    return 0;
}
static int parse_int(const char *s, int *out) {
    if (!s || !*s) return 0;
    int sign = 1, v = 0, any = 0;
    if (*s == '-') { sign = -1; s++; }
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; any = 1; }
    if (!any || *s) return 0;
    *out = sign * v;
    return 1;
}

/* ---------- seasonal resource packs ---------- */

typedef struct {
    const char *name;
    const unsigned char *data;
    unsigned int len;
    const char *file_name;
} PackDef;

static const PackDef PACKS[4] = {
    { "rc_fall_java", rc_fall_java, rc_fall_java_len, "trueseason-fall-java.zip" },
    { "rc_winter_java", rc_winter_java, rc_winter_java_len, "trueseason-winter-java.zip" },
    { "rc_fall_bedrock", rc_fall_bedrock, rc_fall_bedrock_len, "trueseason-fall-bedrock.mcpack" },
    { "rc_winter_bedrock", rc_winter_bedrock, rc_winter_bedrock_len, "trueseason-winter-bedrock.mcpack" },
};

static char found_nm[80];
static void mark_found(void) {
    for (int k = 0; k < 4; k++)
        if (strcmp(found_nm, PACKS[k].name) == 0) g.packs_ok |= (1 << k);
}
static void scan_compound(NR *r);
static void scan_list(NR *r) {
    if (r->end - r->p < 1) { r->err = 1; return; }
    uint8_t et = *r->p++;
    uint32_t count = nu32(r);
    if (r->err) return;
    for (uint32_t i = 0; i < count && !r->err; i++) {
        if (et == 10) {
            if (r->end - r->p < 1) { r->err = 1; break; }
            uint8_t ft = *r->p++;
            if (ft != 10) { nskip(r, ft, 1); continue; }
            char nm[64];
            if (!nread_str(r, nm, sizeof(nm))) return;
            scan_compound(r);
        } else {
            nskip(r, et, 1);
        }
    }
}
static void scan_compound(NR *r) {
    for (;;) {
        if (r->err || r->end - r->p < 1) return;
        uint8_t t = *r->p++;
        if (!t) return;
        char key[64];
        key[0] = 0;
        if (!nread_str(r, key, sizeof(key))) return;
        if (t == 8) {
            char val[80];
            if (!nread_str(r, val, sizeof(val))) return;
            if (strcmp(key, "name") == 0) { strcpy(found_nm, val); mark_found(); }
            continue;
        }
        if (t == 10) { scan_compound(r); continue; }
        if (t == 9) { scan_list(r); continue; }
        nskip(r, t, 1);
    }
}

static void refresh_packs_list(uint64_t ctx) {
    static uint8_t buf[4096];
    int n = calcite_v1_resource_pack_list(ctx, buf, sizeof(buf));
    g.packs_ok = 0;
    found_nm[0] = 0;
    if (n <= 1 || (size_t)n > sizeof(buf)) return;
    NR r = { buf, buf + n, 0 };
    uint8_t root = *r.p++;
    if (root == 9 && r.end - r.p >= 5 && r.p[0] == 10) {
        /* Calcite's pack list: [9][element type 10][count u32], then count
           compound payloads, each a run of entries ended by a 0 byte. */
        r.p += 1;
        uint32_t count = nu32(&r);
        for (uint32_t i = 0; i < count && !r.err; i++) scan_compound(&r);
    } else if (root == 9) {
        char nm[64];
        if (!nread_str(&r, nm, sizeof(nm))) return;
        scan_compound(&r);
    } else if (root == 10) {
        scan_list(&r);
    }
}

static void publish_packs(uint64_t ctx) {
    refresh_packs_list(ctx);
    for (int i = 0; i < 4; i++) {
        if (g.packs_ok & (1 << i)) continue;
        const PackDef *p = &PACKS[i];
        uint64_t op = 0;
        int32_t rc = calcite_v1_resource_pack_publish(ctx, (const uint8_t *)p->name, strlen(p->name),
                                                      CALCITE_V1_PACK_SOURCE_ZIP, p->data, p->len,
                                                      (const uint8_t *)p->file_name, strlen(p->file_name),
                                                      0, &op);
        if (rc < 0) {
            if (g.packs_tries <= 1) {
                char err[256];
                err[0] = 0;
                calcite_v1_last_error(ctx, (uint8_t *)err, sizeof(err) - 1);
                err[sizeof(err) - 1] = 0;
                char msg[352];
                snprintf(msg, sizeof(msg), "pack %s publish failed rc=%d: %s", p->name, (int)rc, err);
                logmsg(ctx, CALCITE_V1_LOG_LEVEL_WARN, msg);
            }
        } else {
            g.packs_ok |= (1 << i);
        }
    }
}

static int season_pack_indices(int season, int *java, int *bedrock) {
    if (season == SEASON_FALL) { *java = 0; *bedrock = 2; return 1; }
    if (season == SEASON_WINTER) { *java = 1; *bedrock = 3; return 1; }
    return 0;
}

static void send_pack_offer(uint64_t ctx, uint64_t player, int season) {
    int ji = 0, bi = 0;
    if (!season_pack_indices(season, &ji, &bi)) return;
    int have = 0;
    char jurl[512] = "", burl[512] = "";
    uint64_t conn = 0;
    if (calcite_v1_player_connection(ctx, player, &conn) < 0 || !conn) return;
    have |= (calcite_v1_resource_pack_url(ctx, conn, (const uint8_t *)PACKS[ji].name, strlen(PACKS[ji].name),
                                          (uint8_t *)jurl, sizeof(jurl) - 1) > 0);
    have |= (calcite_v1_resource_pack_url(ctx, conn, (const uint8_t *)PACKS[bi].name, strlen(PACKS[bi].name),
                                          (uint8_t *)burl, sizeof(burl) - 1) > 0);
    if (!have) return;
    if (jurl[0]) jurl[sizeof(jurl) - 1] = 0;
    if (burl[0]) burl[sizeof(burl) - 1] = 0;
    char jb[1024], bb[1024];
    if (jurl[0]) snprintf(jb, sizeof(jb), "<yellow><click:open_url:'%s'>Java pack</click></yellow> <gray>(%s)</gray>", jurl, PACKS[ji].file_name);
    else snprintf(jb, sizeof(jb), "<gray>Java pack pending</gray>");
    if (burl[0]) snprintf(bb, sizeof(bb), "<yellow><click:open_url:'%s'>Bedrock pack</click></yellow> <gray>(%s)</gray>", burl, PACKS[bi].file_name);
    else snprintf(bb, sizeof(bb), "<gray>Bedrock pack pending</gray>");
    char markup[1400];
    snprintf(markup, sizeof(markup),
             "<gold>TrueSeason</gold> <gray>seasonal look for this time of year:</gray>\n%s\n%s",
             jb, bb);
    static uint8_t text[2048];
    int len = calcite_v1_text_parse(ctx, (const uint8_t *)markup, strlen(markup), text, sizeof(text));
    if (len < 0 || (size_t)len > sizeof(text)) return;
    calcite_v1_player_send(ctx, player, text, (size_t)len, 0u);
}

static uint64_t event_read_player(uint64_t ctx) {
    static uint8_t buf[2048];
    int len = calcite_v1_invocation_input(ctx, buf, sizeof(buf));
    if (len <= 0 || (size_t)len > sizeof(buf)) return 0;
    NR r = { buf, buf + len, 0 };
    if (r.end - r.p < 1 || *r.p++ != 10) return 0;
    while (!r.err) {
        if (r.end - r.p < 1) break;
        uint8_t t = *r.p++;
        if (!t) break;
        uint16_t nl = nu16(&r);
        if (r.err || (size_t)(r.end - r.p) < nl) break;
        const uint8_t *nm = r.p; r.p += nl;
        if (t == 4 && name_is(nm, nl, "player")) return nu64(&r);
        if (!nskip(&r, t, 1)) break;
    }
    return 0;
}

static void on_player_join(uint64_t ctx) {
    uint64_t player = event_read_player(ctx);
    if (!player) return;
    int64_t day = 0;
    CalciteV1WorldState ws;
    if (g.overworld && calcite_v1_world_state(ctx, g.overworld, (uint8_t *)&ws, sizeof(ws)) >= 0) day = ws.day;
    int ds = 0, yd = 0;
    int s = current_season(ctx, day, &ds, &yd);
    send_pack_offer(ctx, player, s);
}

static void cmd_help(uint64_t ctx) {
    reply_markup(ctx,
        "<gold>TrueSeason</gold> <gray>- realistic wind, seasons, dunes and temperature.\n"
        "<yellow>/season status<gray> - show season, wind, storm and dune state\n"
        "<yellow>/season set <spring|summer|fall|winter> [0-100]<gray> - jump to a point in a season\n"
        "<yellow>/season storm <gale|blizzard|off> [seconds]<gray> - schedule or cancel a storm\n"
        "<yellow>/season wind <north|east|south|west|degrees><gray> - turn the wind\n"
        "<yellow>/season timelapse<gray> - play a whole year in about a minute\n"
        "<yellow>/season dunes <on|off><gray> - toggle walking dunes\n"
        "<yellow>/season dunes area <x> <z> <radius>|off<gray> - confine dune drift to one area\n"
        "<yellow>/season blizzards <on|off><gray> - toggle blizzards; off ends an active one\n"
        "<yellow>/season pack [season]<gray> - download links for this season's look\n"
        "<yellow>/season hold<gray> - freeze the current season in place\n"
        "<yellow>/season resume<gray> - let a held season continue\n"
        "<yellow>/season length <days><gray> - days per season (1-30)\n"
        "<yellow>/season freezing <on|off><gray> - toggle blizzard freezing damage\n"
        "<yellow>/season reload<gray> - reload config.toml", 0);
}

static void cmd_status(uint64_t ctx) {
    refresh_packs_list(ctx);
    int64_t day = 0;
    CalciteV1WorldState ws;
    uint32_t wk = 0;
    if (g.overworld && calcite_v1_world_state(ctx, g.overworld, (uint8_t *)&ws, sizeof(ws)) >= 0) { day = ws.day; wk = ws.flags; }
    int ds = 0, yd = 0;
    int s = current_season(ctx, day, &ds, &yd);
    double wx, wz; vec_to_wind(g.wind_deg, &wx, &wz);
    char wxs[128], gxs[64];
    if (g.blizzard_active) {
        if (g.blizzard_name[0]) snprintf(wxs, sizeof(wxs), "blizzard: %s", g.blizzard_name);
        else snprintf(wxs, sizeof(wxs), "blizzard");
    } else if (wk & CALCITE_V1_WORLD_FLAG_THUNDERING) snprintf(wxs, sizeof(wxs), "thunder");
    else if (wk & CALCITE_V1_WORLD_FLAG_RAINING) snprintf(wxs, sizeof(wxs), s == SEASON_WINTER ? "snow/rain" : "rain");
    else if (g.blizzard_warned) snprintf(wxs, sizeof(wxs), "blizzard warning");
    else snprintf(wxs, sizeof(wxs), "clear");
    if (g.gale_active) {
        if (g.gale_name[0]) snprintf(gxs, sizeof(gxs), ", gale: %s", g.gale_name);
        else snprintf(gxs, sizeof(gxs), ", gale");
    } else gxs[0] = 0;
    char packs_s[160];
    packs_s[0] = 0;
    size_t pl = 0;
    for (int k = 0; k < 4; k++) {
        if (!(g.packs_ok & (1 << k))) continue;
        int n = snprintf(packs_s + pl, sizeof(packs_s) - pl, "%s%s", pl ? ", " : "", PACKS[k].name);
        if (n < 0 || (size_t)n >= sizeof(packs_s) - pl) break;
        pl += (size_t)n;
    }
    if (!pl) strcpy(packs_s, "none yet");
    char out[896];
    snprintf(out, sizeof(out),
        "<gold>TrueSeason</gold> <gray>|</gray> <yellow>%s day %d</yellow> <gray>(year day %d/%d)%s</gray>\n"
        "<aqua>Wind</aqua> %s (%d deg) strength %d%%%s%s\n"
        "<green>Dunes</green> %s <gray>|</gray> <green>Temperature</green> %s <gray>|</gray> <green>Seasons</green> %s <gray>|</gray> <green>Freezing</green> %s <gray>|</gray> <green>Blizzards</green> %s\n"
        "<gray>Simulating %d loaded chunks globally | season length %d days</gray>\n"
        "<gray>Weather: %s%s%s</gray>\n"
        "<gray>Packs: %s</gray>",
        season_name(s), ds + 1, yd + 1, year_days(), g.hold ? " <gold>[HELD]</gold>" : "",
        wind_name(g.wind_deg), (int)g.wind_deg, (int)(current_wind_strength(ctx) * 100.0),
        g.gale_active ? " <gold>[GALE]</gold>" : "",
        g.gale_warned && !g.gale_active ? " <yellow>[gale warning]</yellow>" : "",
        g.dunes_on ? "ON" : "OFF",
        g.en_temperature ? "ON" : "OFF",
        g.en_seasons ? "ON" : "OFF",
        g.en_freezing ? "ON" : "OFF",
        g.en_blizzards ? "ON" : "OFF",
        g.chunk_count, season_len(),
        wxs, gxs,
        g.timelapse_left > 0 ? ", timelapse" : "",
        packs_s);
    reply_markup(ctx, out, 0);
}

static void cmd_season(uint64_t ctx) {
    char args[1024];
    uint64_t sender = 0;
    read_cmd(ctx, &sender, args, sizeof(args));
    char w1[64], w2[64], w3[64];
    arg_word(args, 0, w1, sizeof(w1));
    arg_word(args, 1, w2, sizeof(w2));
    arg_word(args, 2, w3, sizeof(w3));
    if (!w1[0] || strcmp(w1, "help") == 0) { cmd_help(ctx); return; }
    if (strcmp(w1, "status") == 0) { cmd_status(ctx); return; }
    if (strcmp(w1, "reload") == 0) {
        parse_config(ctx);
        reply_markup(ctx, "<green>Reloaded TrueSeason config.toml.", 0);
        return;
    }
    if (strcmp(w1, "set") == 0) {
        if (!w2[0]) { reply_markup(ctx, "<red>Usage: /season set <spring|summer|fall|winter> [0-100]", 1); return; }
        int s = -1;
        if (strcmp(w2, "spring") == 0) s = SEASON_SPRING;
        else if (strcmp(w2, "summer") == 0) s = SEASON_SUMMER;
        else if (strcmp(w2, "fall") == 0 || strcmp(w2, "autumn") == 0) s = SEASON_FALL;
        else if (strcmp(w2, "winter") == 0) s = SEASON_WINTER;
        if (s < 0) { reply_markup(ctx, "<red>Unknown season. Use spring, summer, fall or winter.", 1); return; }
        int pct = 0;
        if (w3[0]) { if (!parse_int(w3, &pct)) { reply_markup(ctx, "<red>Percent must be a number from 0 to 100.", 1); return; } }
        if (pct < 0) pct = 0; if (pct > 100) pct = 100;
        int dseas = (pct * season_len()) / 100;
        if (dseas >= season_len()) dseas = season_len() - 1;
        int64_t day = 0;
        CalciteV1WorldState ws;
        if (g.overworld && calcite_v1_world_state(ctx, g.overworld, (uint8_t *)&ws, sizeof(ws)) >= 0) day = ws.day;
        g.override = 1;
        g.override_season = s;
        g.override_year_day = s * season_len() + dseas;
        g.override_set_tick = day;
        g.timelapse_left = 0; g.virtual_days = 0;
        g.hold = 0;
        g.dirty = 1;
        char out[160];
        snprintf(out, sizeof(out), "<green>Season set to <yellow>%s day %d</yellow>.", season_name(s), dseas + 1);
        reply_markup(ctx, out, 0);
        return;
    }
    if (strcmp(w1, "storm") == 0) {
        if (!w2[0]) { reply_markup(ctx, "<red>Usage: /season storm <gale|blizzard|off> [seconds]", 1); return; }
        if (strcmp(w2, "off") == 0) {
            g.gale_active = 0; g.gale_warned = 0; g.next_gale = 0; g.gale_name[0] = 0; g.gale_sched = 0;
            g.blizzard_active = 0; g.blizzard_warned = 0; g.next_blizzard = 0; g.blizzard_name[0] = 0; g.blizzard_sched = 0;
            g.dirty = 1;
            reply_markup(ctx, "<green>All storms cancelled.", 0);
            return;
        }
        int secs = 0;
        if (w3[0] && (!parse_int(w3, &secs) || secs < 0)) { reply_markup(ctx, "<red>Seconds must be a non-negative number.", 1); return; }
        if (secs > 3600) secs = 3600;
        if (strcmp(w2, "gale") == 0) {
            g.gale_active = 0;
            g.next_gale = g.tick + (int64_t)secs * 20;
            if (g.next_gale <= g.tick) g.next_gale = g.tick + 1;
            g.gale_warned = 0;
            g.gale_sched = 1;
            pick_storm_name(ctx, g.gale_name, sizeof(g.gale_name));
            char out[200];
            snprintf(out, sizeof(out), "<green>Gale <gold>%s</gold> scheduled in %d seconds.", g.gale_name, secs);
            reply_markup(ctx, out, 0);
        } else if (strcmp(w2, "blizzard") == 0) {
            g.blizzard_active = 0;
            g.next_blizzard = g.tick + (int64_t)secs * 20;
            if (g.next_blizzard <= g.tick) g.next_blizzard = g.tick + 1;
            g.blizzard_warned = 0;
            g.blizzard_sched = 1;
            pick_storm_name(ctx, g.blizzard_name, sizeof(g.blizzard_name));
            char out[200];
            snprintf(out, sizeof(out), "<green>Blizzard <gold>%s</gold> scheduled in %d seconds.", g.blizzard_name, secs);
            reply_markup(ctx, out, 0);
        } else {
            reply_markup(ctx, "<red>Unknown storm. Use gale, blizzard or off.", 1);
        }
        return;
    }
    if (strcmp(w1, "wind") == 0) {
        double deg = -1.0;
        if (strcmp(w2, "north") == 0) deg = 0;
        else if (strcmp(w2, "east") == 0) deg = 90;
        else if (strcmp(w2, "south") == 0) deg = 180;
        else if (strcmp(w2, "west") == 0) deg = 270;
        else { int v = 0; if (parse_int(w2, &v)) deg = v; }
        if (deg < 0) { reply_markup(ctx, "<red>Usage: /season wind <north|east|south|west|degrees>", 1); return; }
        deg = d_fmod(deg, 360.0);
        if (deg < 0) deg += 360.0;
        g.wind_deg = deg;
        g.wind_locked = 1;
        g.dirty = 1;
        char out[160];
        snprintf(out, sizeof(out), "<green>Wind now blows toward <yellow>%s</yellow> (%d°).", wind_name(deg), (int)deg);
        reply_markup(ctx, out, 0);
        return;
    }
    if (strcmp(w1, "timelapse") == 0) {
        g.override = 0;
        g.hold = 0;
        g.timelapse_left = 1200;
        g.virtual_days = 0;
        reply_markup(ctx, "<green>Timelapse: a whole year in about a minute.", 0);
        return;
    }
    if (strcmp(w1, "debug") == 0) {
        int32_t dx = 1000, dy = 80, dz = 1000, passes = 4;
        if (w2[0]) parse_int(w2, &dx);
        if (w3[0]) parse_int(w3, &dz);
        char w4[64]; arg_word(args, 3, w4, sizeof(w4));
        if (w4[0] && parse_int(w4, &passes) && passes > 0) { if (passes > 50) passes = 50; }
        else passes = 4;
        if (g.overworld && find_surface(ctx, g.overworld, dx, dz, &dy)) { /* use surface height */ }
        CalciteV1WorldState ws;
        int64_t day = 0;
        if (g.overworld && calcite_v1_world_state(ctx, g.overworld, (uint8_t *)&ws, sizeof(ws)) >= 0) day = ws.day;
        int ds = 0, yd = 0;
        int s = current_season(ctx, day, &ds, &yd);
        CalciteV1PlayerInfo fake;
        memset(&fake, 0, sizeof(fake));
        fake.world = g.overworld;
        fake.x = dx; fake.y = dy; fake.z = dz;
        double wx, wz; vec_to_wind(g.wind_deg, &wx, &wz);
        double st = current_wind_strength(ctx);
        int64_t before = g.changes;
        for (int k = 0; k < passes; k++) {
            season_tick_player(ctx, &fake, s, ds, yd, wx, wz, st, g.blizzard_active);
            heat_tick_player(ctx, &fake, s, g.blizzard_active);
            gale_tick_player(ctx, &fake, wx, wz, st);
            dunes_tick_player(ctx, &fake, s, wx, wz, st);
        }
        char out[200];
        snprintf(out, sizeof(out), "<green>Debug simulated %d passes at %d %d %d: %d block writes.", passes, dx, dy, dz, (int)(g.changes - before));
        reply_markup(ctx, out, 0);
        return;
    }
    if (strcmp(w1, "biome") == 0) {
        int32_t dx = 0, dz = 0, dy = 0;
        if (w2[0]) parse_int(w2, &dx);
        if (w3[0]) parse_int(w3, &dz);
        if (!g.overworld) { reply_markup(ctx, "<red>No overworld yet.", 1); return; }
        if (!find_surface(ctx, g.overworld, dx, dz, &dy)) { reply_markup(ctx, "<red>No surface found there.", 1); return; }
        uint32_t st = 0;
        char full[200], b[64];
        b[0] = 0;
        if (get_block(ctx, g.overworld, dx, dy, dz, &st) >= 0 && get_state_name(ctx, st, full, sizeof(full))) {
            state_base(full, b, sizeof(b));
        }
        char msg[320];
        snprintf(msg, sizeof(msg), "<green>surface(%d,%d,%d): %s%s</green>", dx, dy, dz, b[0] ? b : "(?)",
                 excluded_ground_base(b) ? " <yellow>[no seasons here]</yellow>" : "");
        reply_markup(ctx, msg, 0);
        return;
    }
    if (strcmp(w1, "dunes") == 0) {
        if (strcmp(w2, "area") == 0) {
            if (strcmp(w3, "off") == 0) {
                g.dune_area = 0; g.dune_r = 0;
                g.dirty = 1;
                reply_markup(ctx, "<green>Dunes drift over the whole world again.", 0);
                return;
            }
            char w4[64], w5[64];
            arg_word(args, 3, w4, sizeof(w4));
            arg_word(args, 4, w5, sizeof(w5));
            int ax = 0, az = 0, ar = 0;
            if (!w3[0] || !parse_int(w3, &ax) || !w4[0] || !parse_int(w4, &az) || !w5[0] || !parse_int(w5, &ar)) {
                reply_markup(ctx, "<red>Usage: /season dunes area <x> <z> <radius> | /season dunes area off", 1);
                return;
            }
            if (ar < 8) ar = 8;
            if (ar > 512) ar = 512;
            g.dune_area = 1; g.dune_cx = ax; g.dune_cz = az; g.dune_r = ar;
            g.dirty = 1;
            char out[160];
            snprintf(out, sizeof(out), "<green>Dunes confined to a %d-block radius around %d %d.", ar, ax, az);
            reply_markup(ctx, out, 0);
            return;
        }
        if (strcmp(w2, "on") == 0) g.dunes_on = 1;
        else if (strcmp(w2, "off") == 0) g.dunes_on = 0;
        else { reply_markup(ctx, "<red>Usage: /season dunes <on|off|area ...>", 1); return; }
        g.dirty = 1;
        reply_markup(ctx, g.dunes_on ? "<green>Moving dunes enabled." : "<green>Moving dunes disabled.", 0);
        return;
    }
    if (strcmp(w1, "hold") == 0) {
        int64_t day = 0;
        CalciteV1WorldState ws;
        if (g.overworld && calcite_v1_world_state(ctx, g.overworld, (uint8_t *)&ws, sizeof(ws)) >= 0) day = ws.day;
        int ds = 0, yd = 0;
        int s = current_season(ctx, day, &ds, &yd);
        g.hold = 1; g.hold_season = s; g.hold_ds = ds;
        g.dirty = 1;
        char out[192];
        snprintf(out, sizeof(out), "<green>Seasons held at <yellow>%s day %d</yellow>. Use /season resume to continue.", season_name(s), ds + 1);
        reply_markup(ctx, out, 0);
        return;
    }
    if (strcmp(w1, "resume") == 0) {
        if (!g.hold) { reply_markup(ctx, "<red>Seasons are not held.", 1); return; }
        g.hold = 0; g.dirty = 1;
        reply_markup(ctx, "<green>Seasons resumed.", 0);
        return;
    }
    if (strcmp(w1, "freezing") == 0) {
        if (strcmp(w2, "on") == 0) g.en_freezing = 1;
        else if (strcmp(w2, "off") == 0) g.en_freezing = 0;
        else { reply_markup(ctx, "<red>Usage: /season freezing <on|off>", 1); return; }
        g.dirty = 1;
        reply_markup(ctx, g.en_freezing ? "<green>Freezing damage enabled." : "<green>Freezing damage disabled.", 0);
        return;
    }
    if (strcmp(w1, "blizzards") == 0) {
        if (strcmp(w2, "on") == 0) g.en_blizzards = 1;
        else if (strcmp(w2, "off") == 0) {
            g.en_blizzards = 0;
            g.blizzard_active = 0; g.blizzard_warned = 0; g.next_blizzard = 0;
            g.blizzard_name[0] = 0; g.blizzard_sched = 0;
        } else { reply_markup(ctx, "<red>Usage: /season blizzards <on|off>", 1); return; }
        g.dirty = 1;
        reply_markup(ctx, g.en_blizzards ? "<green>Blizzards enabled." : "<green>Blizzards disabled; any active blizzard has ended.", 0);
        return;
    }
    if (strcmp(w1, "length") == 0) {
        int v = 0;
        if (!w2[0] || !parse_int(w2, &v)) { reply_markup(ctx, "<red>Usage: /season length <days per season 1-30>", 1); return; }
        if (v < 1) v = 1;
        if (v > 30) v = 30;
        g.season_len = v;
        if (g.hold_ds >= v) g.hold_ds = v - 1;
        if (g.override_year_day >= v * 4) g.override_year_day = v * 4 - 1;
        g.dirty = 1;
        char out[160];
        snprintf(out, sizeof(out), "<green>Season length set to <yellow>%d days</yellow> (year = %d days).", v, v * 4);
        reply_markup(ctx, out, 0);
        return;
    }
    if (strcmp(w1, "pack") == 0) {
        int64_t day = 0;
        CalciteV1WorldState ws;
        if (g.overworld && calcite_v1_world_state(ctx, g.overworld, (uint8_t *)&ws, sizeof(ws)) >= 0) day = ws.day;
        int dsx = 0, ydx = 0;
        int s = current_season(ctx, day, &dsx, &ydx);
        if (w2[0]) {
            if (strcmp(w2, "spring") == 0) s = SEASON_SPRING;
            else if (strcmp(w2, "summer") == 0) s = SEASON_SUMMER;
            else if (strcmp(w2, "fall") == 0) s = SEASON_FALL;
            else if (strcmp(w2, "winter") == 0) s = SEASON_WINTER;
        }
        if (!sender) { reply_markup(ctx, "<red>Run /season pack as a player to get download links.", 1); return; }
        int ji = 0, bi = 0;
        if (!season_pack_indices(s, &ji, &bi)) {
            reply_markup(ctx, "<gray>Seasonal packs exist for fall and winter only.</gray>", 0);
            return;
        }
        if ((g.packs_ok & ((1u << ji) | (1u << bi))) != ((1u << ji) | (1u << bi))) {
            reply_markup(ctx, "<yellow>Packs are still being published; try again shortly.</yellow>", 1);
            return;
        }
        send_pack_offer(ctx, sender, s);
        reply_markup(ctx, "<green>Pack links sent to your chat.</green>", 0);
        return;
    }
    reply_markup(ctx, "<red>Unknown /season subcommand. Try /season help", 1);
}

static int64_t event_read_pos_state(uint64_t ctx, uint64_t *player, uint64_t *world, int32_t pos[3], uint32_t *state) {
    static uint8_t buf[4096];
    *player = 0; *world = 0; *state = 0; pos[0] = pos[1] = pos[2] = 0;
    int len = calcite_v1_invocation_input(ctx, buf, sizeof(buf));
    if (len <= 0 || (size_t)len > sizeof(buf)) return 0;
    NR r = { buf, buf + len, 0 };
    if (r.end - r.p < 1 || *r.p++ != 10) return 0;
    while (!r.err) {
        if (r.end - r.p < 1) break;
        uint8_t t = *r.p++;
        if (!t) break;
        uint16_t nl = nu16(&r);
        if (r.err || (size_t)(r.end - r.p) < nl) break;
        const uint8_t *nm = r.p; r.p += nl;
        if (t == 4 && name_is(nm, nl, "player")) *player = nu64(&r);
        else if (t == 4 && name_is(nm, nl, "world")) *world = nu64(&r);
        else if (t == 11 && name_is(nm, nl, "pos")) {
            uint32_t n = nu32(&r);
            if (r.err || n != 3 || r.end - r.p < 12) break;
            pos[0] = (int32_t)nu32(&r); pos[1] = (int32_t)nu32(&r); pos[2] = (int32_t)nu32(&r);
        } else if ((t == 1 || t == 2 || t == 3 || t == 4) && name_is(nm, nl, "state")) {
            if (t == 1) *state = *r.p++;
            else if (t == 2) *state = nu16(&r);
            else if (t == 3) *state = nu32(&r);
            else *state = (uint32_t)nu64(&r);
        } else if (!nskip(&r, t, 1)) break;
    }
    return 1;
}

static void on_block_break(uint64_t ctx) {
    uint64_t player = 0, world = 0;
    int32_t pos[3];
    uint32_t state = 0;
    if (!event_read_pos_state(ctx, &player, &world, pos, &state)) return;
    if (!g.en_trees) return;
    char full[200], b[64];
    if (!state || !get_state_name(ctx, state, full, sizeof(full))) return;
    state_base(full, b, sizeof(b));
    if (!is_log_base(b)) return;
    if (!world) {
        CalciteV1Location loc;
        if (player && calcite_v1_player_location(ctx, player, (uint8_t *)&loc, sizeof(loc)) >= 0) world = loc.world;
    }
    if (!world) return;
    /* The next wind gust tears the crown off a trunk that has been cut. */
    note_pending_leaf_fall(world, pos[0], pos[1], pos[2]);
}

static void on_projectile_launch(uint64_t ctx) {
    if (!g.en_wind) return;
    static uint8_t buf[4096];
    int len = calcite_v1_invocation_input(ctx, buf, sizeof(buf));
    if (len <= 0 || (size_t)len > sizeof(buf)) return;
    NR r = { buf, buf + len, 0 };
    if (r.end - r.p < 1 || *r.p++ != 10) return;
    double vel[3] = { 0, 0, 0 };
    int have = 0;
    while (!r.err) {
        if (r.end - r.p < 1) break;
        uint8_t t = *r.p++;
        if (!t) break;
        uint16_t nl = nu16(&r);
        if (r.err || (size_t)(r.end - r.p) < nl) break;
        const uint8_t *nm = r.p; r.p += nl;
        if (t == 9 && name_is(nm, nl, "velocity")) {
            uint8_t elem = *r.p++;
            uint32_t n = nu32(&r);
            if (!r.err && elem == 6 && n == 3) {
                for (int i = 0; i < 3; i++) {
                    uint64_t hi = nu32(&r), lo = nu32(&r), u = (hi << 32) | lo;
                    memcpy(&vel[i], &u, 8);
                }
                have = 1;
            } else if (!r.err) { for (uint32_t i = 0; i < n; i++) if (!nskip(&r, elem, 1)) break; }
        } else if (!nskip(&r, t, 1)) break;
    }
    if (!have) return;
    double wx, wz; vec_to_wind(g.wind_deg, &wx, &wz);
    double drift = current_wind_strength(ctx) * 0.06;
    vel[0] += wx * drift;
    vel[2] += wz * drift;
    uint8_t out[128];
    NW w = { out, sizeof(out), 0, 0 };
    wu8(&w, 9); wstr(&w, "velocity"); wu8(&w, 6); wu32(&w, 3);
    for (int i = 0; i < 3; i++) {
        uint64_t u; memcpy(&u, &vel[i], 8);
        wu32(&w, (uint32_t)(u >> 32)); wu32(&w, (uint32_t)u);
    }
    if (!w.err) calcite_v1_event_set_field(ctx, (const uint8_t *)"velocity", 8, out, w.len);
}

/* ---------- loaded chunk discovery / simulation ---------- */

static void add_sim_chunk(uint64_t world, int32_t cx, int32_t cz) {
    for (int i = 0; i < MAX_CHUNKS; i++) {
        SimChunk *c = &g.chunks[i];
        if (c->valid && c->world == world && c->cx == cx && c->cz == cz) {
            c->last_seen = g.tick;
            return;
        }
    }
    for (int i = 0; i < MAX_CHUNKS; i++) {
        SimChunk *c = &g.chunks[i];
        if (!c->valid) {
            c->valid = 1;
            c->world = world;
            c->cx = cx;
            c->cz = cz;
            c->last_seen = g.tick;
            c->stage = (int)((cx * 3 + cz * 5) & 7) % 5;
            g.chunk_count++;
            return;
        }
    }
}

static void discover_chunks_around(uint64_t ctx, uint64_t world, int32_t center_cx, int32_t center_cz, int radius) {
    for (int dz = -radius; dz <= radius; dz++) {
        for (int dx = -radius; dx <= radius; dx++) {
            int32_t cx = center_cx + dx, cz = center_cz + dz;
            if (calcite_v1_chunk_loaded(ctx, world, cx, cz) > 0) add_sim_chunk(world, cx, cz);
        }
    }
}

static void discover_chunks(uint64_t ctx, const uint8_t *pbuf, int pcount) {
    if (!g.overworld) return;
    if (g.last_discover == 0 || g.tick - g.last_discover >= 100) {
        g.last_discover = g.tick;
        discover_chunks_around(ctx, g.overworld, 0, 0, 28);
        /* also rediscover all known chunks and drop unloaded ones */
        int live = 0;
        for (int i = 0; i < MAX_CHUNKS; i++) {
            SimChunk *c = &g.chunks[i];
            if (!c->valid) continue;
            if (c->world == g.overworld && calcite_v1_chunk_loaded(ctx, c->world, c->cx, c->cz) <= 0) {
                c->valid = 0;
                continue;
            }
            live++;
        }
        g.chunk_count = live;
    }
    if (pcount > 0 && (g.last_player_discover == 0 || g.tick - g.last_player_discover >= 40)) {
        g.last_player_discover = g.tick;
        for (int i = 0; i < pcount; i++) {
            const CalciteV1PlayerInfo *pi = (const CalciteV1PlayerInfo *)(pbuf + (size_t)i * sizeof(CalciteV1PlayerInfo));
            if (pi->world != g.overworld) continue;
            int32_t pcx = (int32_t)(pi->x >= 0 ? pi->x / 16.0 : (pi->x - 15) / 16);
            int32_t pcz = (int32_t)(pi->z >= 0 ? pi->z / 16.0 : (pi->z - 15) / 16);
            discover_chunks_around(ctx, g.overworld, pcx, pcz, 8);
        }
    }
}

typedef struct {
    char species[24];
    uint32_t state;
} LeafCacheEntry;
static LeafCacheEntry g_leaf_cache[24];
static int g_leaf_cache_n;

static uint32_t leaf_state_for_log(uint64_t ctx, const char *logbase) {
    char sp[24];
    const char *p = logbase;
    if (starts_with(p, "stripped_")) p += 9;
    size_t n = strlen(p);
    if (ends_with(p, "_log")) n -= 4;
    else if (ends_with(p, "_wood")) n -= 5;
    else if (ends_with(p, "_stem") || ends_with(p, "_hyphae")) return 0;
    else return 0;
    if (n == 0 || n >= sizeof(sp)) return 0;
    memcpy(sp, p, n); sp[n] = 0;
    if (strcmp(sp, "crimson") == 0 || strcmp(sp, "warped") == 0) return 0;
    for (int i = 0; i < g_leaf_cache_n; i++) {
        if (strcmp(g_leaf_cache[i].species, sp) == 0) return g_leaf_cache[i].state;
    }
    char name[64];
    uint32_t st = 0;
    snprintf(name, sizeof(name), "minecraft:%s_leaves[persistent=true]", sp);
    if (!resolve_state(ctx, name, &st)) {
        snprintf(name, sizeof(name), "minecraft:%s_leaves", sp);
        if (!resolve_state(ctx, name, &st)) return 0;
    }
    if (g_leaf_cache_n < 24) {
        memcpy(g_leaf_cache[g_leaf_cache_n].species, sp, n + 1);
        g_leaf_cache[g_leaf_cache_n].state = st;
        g_leaf_cache_n++;
    }
    return st;
}

static int is_building_block(const char *b) {
    if (!b || !b[0]) return 0;
    if (strstr(b, "plank") || strstr(b, "stairs") || strstr(b, "slab") || strstr(b, "door") ||
        strstr(b, "trapdoor") || strstr(b, "fence") || strstr(b, "glass") || strstr(b, "brick") ||
        strcmp(b, "cobblestone") == 0 || strstr(b, "cobble") || strstr(b, "concrete") ||
        strstr(b, "terracotta") || strstr(b, "wool") || strstr(b, "carpet") ||
        strstr(b, "wall") || strcmp(b, "chest") == 0 || strcmp(b, "crafting_table") == 0 ||
        strstr(b, "furnace") || strstr(b, "bed") || strstr(b, "sign") ||
        strstr(b, "ladder") || strstr(b, "torch") || strstr(b, "lantern") ||
        strstr(b, "shulker") || strstr(b, "barrel") || strstr(b, "farmland") || strstr(b, "path") ||
        strstr(b, "rail") || strstr(b, "iron_") || strstr(b, "copper") || strstr(b, "stone") ||
        strstr(b, "deepslate") || strstr(b, "andesite") || strstr(b, "granite") || strstr(b, "diorite")) return 1;
    return 0;
}

static int is_natural_tree_ground(const char *b) {
    return strcmp(b, "grass_block") == 0 || strcmp(b, "dirt") == 0 || strcmp(b, "coarse_dirt") == 0 ||
        strcmp(b, "podzol") == 0 || strcmp(b, "mycelium") == 0 || strcmp(b, "rooted_dirt") == 0 ||
        strcmp(b, "mud") == 0 || strcmp(b, "moss_block") == 0 || strcmp(b, "snow_block") == 0;
}

/* Confirm a log column is a real standing tree, not a log cabin / post / house corner. */
static int confirmed_tree_log(uint64_t ctx, uint64_t world, int32_t x, int32_t top_log_y, int32_t z, const char *logbase) {
    char base_check[64];
    const char *p = logbase;
    if (starts_with(p, "stripped_")) p += 9;
    memcpy(base_check, p, strlen(p) + 1);
    if (ends_with(base_check, "_wood")) { size_t n = strlen(base_check); memcpy(base_check + n - 5, "_log", 5); }
    int height = 0;
    int32_t y = top_log_y;
    int32_t base_y = top_log_y;
    for (int k = 0; k < 16; k++, y--) {
        uint32_t st = 0;
        if (get_block(ctx, world, x, y, z, &st) < 0) break;
        char full[200], b[64];
        if (!get_state_name(ctx, st, full, sizeof(full))) break;
        state_base(full, b, sizeof(b));
        if (!is_log_base(b)) break;
        char nb[64];
        memcpy(nb, b, strlen(b) + 1);
        if (starts_with(nb, "stripped_")) { for (size_t si = 0; si < strlen(nb + 9) + 1; si++) nb[si] = nb[si + 9]; }
        if (ends_with(nb, "_wood")) { size_t n = strlen(nb); memcpy(nb + n - 5, "_log", 5); }
        if (strcmp(nb, base_check) != 0) break;
        height++;
        base_y = y;
    }
    if (height < 4) return 0;
    /* Bottom must stand on natural ground, not planks/stone/cobblestone. */
    uint32_t below = 0;
    if (get_block(ctx, world, x, base_y - 1, z, &below) < 0) return 0;
    char bfull[200], bb[64];
    if (!get_state_name(ctx, below, bfull, sizeof(bfull))) return 0;
    state_base(bfull, bb, sizeof(bb));
    if (!is_natural_tree_ground(bb)) return 0;
    /* Open sky right above the top log (a house roof or ceiling stops it). */
    for (int k = 1; k <= 3; k++) {
        uint32_t above = 0;
        if (get_block(ctx, world, x, top_log_y + k, z, &above) < 0) return 0;
        char af[200], ab[64];
        if (!get_state_name(ctx, above, af, sizeof(af))) return 0;
        state_base(af, ab, sizeof(ab));
        if (!is_air_base(ab) && !is_leaf_base(ab)) return 0;
    }
    /* No man-made blocks hugging the trunk. */
    for (int yy = base_y; yy <= top_log_y; yy++) {
        for (int dx = -2; dx <= 2; dx++) {
            for (int dz = -2; dz <= 2; dz++) {
                if (dx == 0 && dz == 0) continue;
                uint32_t st = 0;
                if (get_block(ctx, world, x + dx, yy, z + dz, &st) < 0) continue;
                char full[200], b[64];
                if (!get_state_name(ctx, st, full, sizeof(full))) continue;
                state_base(full, b, sizeof(b));
                if (is_building_block(b)) return 0;
            }
        }
    }
    return 1;
}

static void regrow_tree_leaves(uint64_t ctx, uint64_t world, int32_t x, int32_t top_log_y, int32_t z, const char *species) {
    RCDBG("regrow_enter");
    if (!confirmed_tree_log(ctx, world, x, top_log_y, z, species)) return;
    uint32_t leaf = leaf_state_for_log(ctx, species);
    if (!leaf) return;
    /* Never layer a new crown onto a tree that still has leaves: that stacks a
       second crown under/over the existing one. Only regrow a stripped tree. */
    for (int dy = 1; dy <= 4; dy++) {
        int rad = dy <= 2 ? 2 : 1;
        for (int dx = -rad; dx <= rad; dx++) {
            for (int dz = -rad; dz <= rad; dz++) {
                if (dx * dx + dz * dz > (dy <= 1 ? 5 : 4)) continue;
                uint32_t cur = 0;
                if (get_block(ctx, world, x + dx, top_log_y + dy, z + dz, &cur) < 0) continue;
                char full[200], b[64];
                if (!get_state_name(ctx, cur, full, sizeof(full))) continue;
                state_base(full, b, sizeof(b));
                if (is_leaf_base(b)) return;
            }
        }
    }
    for (int dy = 1; dy <= 4; dy++) {
        int rad = dy <= 2 ? 2 : 1;
        for (int dx = -rad; dx <= rad; dx++) {
            for (int dz = -rad; dz <= rad; dz++) {
                if (dx * dx + dz * dz > (dy <= 1 ? 5 : 4)) continue;
                int32_t lx = x + dx, ly = top_log_y + dy, lz = z + dz;
                uint32_t cur = 0;
                if (get_block(ctx, world, lx, ly, lz, &cur) < 0) continue;
                char full[200], b[64];
                if (!get_state_name(ctx, cur, full, sizeof(full))) continue;
                state_base(full, b, sizeof(b));
                if (!is_air_base(b)) continue;
                set_block(ctx, world, lx, ly, lz, leaf,
                          CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
            }
        }
    }
}

static void melt_and_regrow_chunk(uint64_t ctx, SimChunk *c, int season) {
    RCDBG("melt_enter");
    int do_melt = (season == SEASON_SPRING || season == SEASON_SUMMER);
    int do_regrow = (season == SEASON_SPRING);
    if (!do_melt && !do_regrow) return;
    int start = c->melt & 255;
    int span = g.timelapse_left > 0 ? 64 : 32;
    for (int k = 0; k < span; k++) {
        int idx = (start + k) & 255;
        int32_t x = c->cx * 16 + (idx & 15);
        int32_t z = c->cz * 16 + (idx >> 4);
        int32_t top = 0;
        if (!find_surface(ctx, c->world, x, z, &top)) continue;
        if (do_melt) {
            /* Snow layers (1-7) may not count in the motion-blocking heightmap, so scan a band above and below top. */
            for (int dy = 8; dy >= -16; dy--) {
                int32_t y = top + dy;
                uint32_t st = 0;
                if (get_block(ctx, c->world, x, y, z, &st) < 0) continue;
                char full[200], b[64];
                if (!get_state_name(ctx, st, full, sizeof(full))) continue;
                state_base(full, b, sizeof(b));
                if (strcmp(b, "snow") == 0 || strcmp(b, "snow_block") == 0 || strcmp(b, "powder_snow") == 0) {
                    set_block(ctx, c->world, x, y, z, g.air,
                              CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS | CALCITE_V1_BLOCK_UPDATE_SUPPRESS_DROPS);
                }
            }
            /* ice clears too (thin ice melts first) */
            if (season == SEASON_SPRING) {
                for (int dy = 2; dy >= -3; dy--) {
                    int32_t y = top + dy;
                    uint32_t st = 0;
                    if (get_block(ctx, c->world, x, y, z, &st) < 0) continue;
                    char full[200], b[64];
                    if (!get_state_name(ctx, st, full, sizeof(full))) continue;
                    state_base(full, b, sizeof(b));
                    if (is_ice_base(b) && rand_chance(ctx, 2)) {
                        set_block(ctx, c->world, x, y, z, g.water ? g.water : g.air,
                                  CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS);
                    }
                }
            }
        }
        if (do_regrow) {
            /* Look for an exposed log at/near the column top and rebuild a leaf crown around its highest log. */
            int32_t top_log = -9999;
            char species[64];
            species[0] = 0;
            for (int dy = 2; dy >= -10; dy--) {
                int32_t y = top + dy;
                uint32_t st = 0;
                if (get_block(ctx, c->world, x, y, z, &st) < 0) continue;
                char full[200], b[64];
                if (!get_state_name(ctx, st, full, sizeof(full))) continue;
                state_base(full, b, sizeof(b));
                if (is_log_base(b)) {
                    top_log = y;
                    memcpy(species, b, strlen(b) + 1 > sizeof(species) ? sizeof(species) - 1 : strlen(b) + 1);
                    break;
                }
            }
            if (top_log > -9000 && species[0]) {
                regrow_tree_leaves(ctx, c->world, x, top_log, z, species);
            }
        }
    }
    c->melt = (start + span) & 255;
}

static void simulate_chunk_stage(uint64_t ctx, SimChunk *c, int season, int ds, int yd, double wx, double wz, double strength) {
    RCDBG("scs_top");
    if (calcite_v1_chunk_loaded(ctx, c->world, c->cx, c->cz) <= 0) { c->valid = 0; return; }
    CalciteV1PlayerInfo fake;
    memset(&fake, 0, sizeof(fake));
    fake.world = c->world;
    fake.x = (double)c->cx * 16.0 + 8.0;
    fake.z = (double)c->cz * 16.0 + 8.0;
    int32_t top = 0;
    if (!find_surface(ctx, c->world, (int32_t)fake.x, (int32_t)fake.z, &top)) return;
    RCDBG("scs_fs");
    fake.y = (double)top;
    int stage;
    if (g.timelapse_left > 0) {
        /* Timelapse fast-forwards the seasons: mostly weather/season passes, some heat passes. */
        stage = (c->stage % 4 == 0) ? 1 : 0;
        c->stage = (c->stage + 1) % 5;
    } else {
        stage = c->stage % 5;
        c->stage = (stage + 1) % 5;
    }
#ifdef RC_SIM_PROBE
    if (g.timelapse_left > 0) {
        char sp_probe[4];
        int spv = (int)(uintptr_t)(const void *)sp_probe;
        static int32_t s_sn = 0;
        char m[128];
        s_sn++;
        snprintf(m, sizeof(m), "RCSIM n=%d stage=%d season=%d ds=%d yd=%d c=%d,%d sp=%d",
                 (int)s_sn, stage, season, ds, yd, (int)c->cx, (int)c->cz, spv);
        calcite_v1_log(ctx, CALCITE_V1_LOG_LEVEL_INFO, (const uint8_t *)m, strlen(m));
    }
#endif
    if (stage == 0) {
        if (g.en_seasons) {
            if (excluded_column(ctx, c->world, (int32_t)fake.x, top, (int32_t)fake.z)) {
                /* jungle, savanna or desert ground: leave it alone */
            } else if (season == SEASON_SPRING || season == SEASON_SUMMER) {
                RCDBG("pre_melt"); melt_and_regrow_chunk(ctx, c, season); RCDBG("post_melt");
                if (season == SEASON_SPRING) { RCDBG("pre_scorch"); scorch_regrow(ctx, c->world, (int32_t)fake.x, (int32_t)fake.z); RCDBG("post_scorch"); }
                RCDBG("pre_season"); season_tick_player(ctx, &fake, season, ds, yd, wx, wz, strength, g.blizzard_active); RCDBG("post_season");
            } else {
                RCDBG("pre_season"); season_tick_player(ctx, &fake, season, ds, yd, wx, wz, strength, g.blizzard_active); RCDBG("post_season");
            }
        }
    } else if (stage == 1) {
        if (g.en_temperature) { RCDBG("pre_heat"); heat_tick_player(ctx, &fake, season, g.blizzard_active); RCDBG("post_heat"); }
    } else if (stage == 2) {
        if (g.en_wind) gale_tick_player(ctx, &fake, wx, wz, strength);
    } else if (stage == 3) {
        dunes_tick_player(ctx, &fake, season, wx, wz, strength);
        if (season == SEASON_WINTER && g.en_snow && g.en_avalanches) {
            int chance = g.blizzard_active ? 3 : 14;
            if (rand_chance(ctx, chance)) {
                for (int k = 0; k < 6; k++) {
                    uint64_t r = rand_u64(ctx);
                    avalanche_tick(ctx, c->world,
                                   (int32_t)fake.x + (int)(r % 17) - 8,
                                   (int32_t)fake.z + (int)((r >> 16) % 17) - 8);
                }
            }
        }
    } else if (stage == 4) {
        mob_tick_player(ctx, &fake, season, g.blizzard_active);
    }
}

static void simulate_loaded_chunks(uint64_t ctx, int season, int ds, int yd, double wx, double wz, double strength) {
    int want = g.timelapse_left > 0 ? 8 : 6;
    int batch = g.chunk_count < want ? g.chunk_count : want;
    if (batch <= 0) return;
    int checked = 0, ran = 0;
    while (checked < MAX_CHUNKS && ran < batch) {
        SimChunk *c = &g.chunks[g.chunk_cursor];
        g.chunk_cursor = (g.chunk_cursor + 1) % MAX_CHUNKS;
        checked++;
        if (!c->valid) continue;
        simulate_chunk_stage(ctx, c, season, ds, yd, wx, wz, strength);
        RCDBG("slc_ret");
        ran++;
    }
    int live = 0;
    for (int i = 0; i < MAX_CHUNKS; i++) if (g.chunks[i].valid) live++;
    g.chunk_count = live;
    RCDBG("slc_end");
}

/* ---------- main tick ---------- */

static void global_tick(uint64_t ctx) {
    g.tick++;
    if (!g.loaded) {
        parse_config(ctx);
        load_state(ctx);
        if (!g.wind_deg) g.wind_deg = 270.0;
        if (!g.wind_base) g.wind_base = 0.22;
        g.loaded = 1;
        logmsg(ctx, CALCITE_V1_LOG_LEVEL_INFO, "TrueSeason 0.1.0 ready");
    }
    if (!g.overworld) calcite_v1_world_by_name(ctx, (const uint8_t *)"minecraft:overworld", 19, &g.overworld);
    if (!g.nether) calcite_v1_world_by_name(ctx, (const uint8_t *)"minecraft:the_nether", 20, &g.nether);
    int64_t day = 0;
    CalciteV1WorldState ws;
    if (g.overworld && calcite_v1_world_state(ctx, g.overworld, (uint8_t *)&ws, sizeof(ws)) >= 0) day = ws.day;

    if (g.timelapse_left > 0) {
        g.timelapse_left -= 1.0;
        g.virtual_days += (double)year_days() / 1200.0;
        g.override = 0;
        if (g.timelapse_left <= 0.0) {
            g.virtual_days = 0;
            g.timelapse_left = 0;
        }
    }

    int ds = 0, yd = 0;
    int season = current_season(ctx, day, &ds, &yd);
    g.cur_season = season; g.cur_ds = ds; g.cur_yd = yd; g.cur_day = day;

    /* Wind drifts over time unless someone set it. */
    if (g.en_wind && !g.wind_locked && g.tick % 1200 == 0) {
        int delta = (int)(rand_u64(ctx) % 61) - 30;
        g.wind_deg += delta;
        if (g.wind_deg < 0) g.wind_deg += 360;
        if (g.wind_deg >= 360) g.wind_deg -= 360;
        g.dirty = 1;
    }
    if (g.tick % 300 == 0) {
        g.wind_base = 0.15 + (double)(rand_u64(ctx) % 21) / 100.0;
        g.dirty = 1;
    }
    /* A gust every ten to thirty seconds. */
    if (g.next_gust == 0) g.next_gust = g.tick + 20 * (10 + (int)(rand_u64(ctx) % 20));
    if (g.tick >= g.next_gust && !g.gale_active) {
        g.gust_end = g.tick + 40 + (int)(rand_u64(ctx) % 80);
        g.gust_strength = 0.35 + (double)(rand_u64(ctx) % 35) / 100.0;
        g.next_gust = g.tick + 20 * (10 + (int)(rand_u64(ctx) % 25));
        process_pending_leaf_falls(ctx);
    }
    if (g.next_gale == 0) g.next_gale = g.tick + 20 * 60 * (8 + (int)(rand_u64(ctx) % 12));
    if (g.next_blizzard == 0) g.next_blizzard = g.tick + 20 * 60 * (12 + (int)(rand_u64(ctx) % 18));

    weather_schedule_tick(ctx);

    double wx = 0, wz = 0;
    double strength = current_wind_strength(ctx);
    vec_to_wind(g.wind_deg, &wx, &wz);

    static uint8_t pbuf[4096];
    int plen = calcite_v1_server_players(ctx, pbuf, sizeof(pbuf));
    int pcount = plen > 0 ? plen / (int)sizeof(CalciteV1PlayerInfo) : 0;
    discover_chunks(ctx, pbuf, pcount);
#ifdef RC_SIM_PROBE
    if (g.timelapse_left > 0) { char p[4]; char m[64]; int v=(int)(uintptr_t)(const void*)p; snprintf(m,sizeof(m),"RCBEFORE tick=%d sp=%d",(int)g.tick,v); calcite_v1_log(ctx, CALCITE_V1_LOG_LEVEL_INFO,(const uint8_t*)m,strlen(m)); }
#endif
    /* The world simulation runs for every loaded chunk, whether or not a player is near. */
    simulate_loaded_chunks(ctx, season, ds, yd, wx, wz, strength);
#ifdef RC_SIM_PROBE
    if (g.timelapse_left > 0) { char p[4]; char m[64]; int v=(int)(uintptr_t)(const void*)p; snprintf(m,sizeof(m),"RCAFTER tick=%d sp=%d",(int)g.tick,v); calcite_v1_log(ctx, CALCITE_V1_LOG_LEVEL_INFO,(const uint8_t*)m,strlen(m)); }
#endif

    for (int i = 0; i < pcount; i++) {
        const CalciteV1PlayerInfo *pi = (const CalciteV1PlayerInfo *)(pbuf + (size_t)i * sizeof(CalciteV1PlayerInfo));
        int in_overworld = (g.overworld && pi->world == g.overworld);
        int pseason = in_overworld ? season : SEASON_SUMMER;
        if (g.tick % 20 == 0) {
            if (g.en_wind) apply_player_wind(ctx, pi, wx, wz, strength);
            player_environment_tick(ctx, pi, pseason, ds, g.blizzard_active && in_overworld, wx, wz, strength);
            if (in_overworld && season == SEASON_WINTER && g.particle_snow && (g.blizzard_active || g.en_snow)) {
                for (int k = 0; k < 3; k++) {
                    uint64_t rr = rand_u64(ctx);
                    double rx = pi->x + (double)((int)(rr % 19) - 9) + 0.5;
                    double rz = pi->z + (double)((int)((rr >> 8) % 19) - 9) + 0.5;
                    double ry = pi->y + 4.0 + (double)((rr >> 16) % 5);
                    particles_at(ctx, pi->world, g.particle_snow, rx, ry, rz, 2);
                }
            }
        }
        if (g.nether && pi->world == g.nether && g.en_temperature && g.tick % 40 == 0) {
            /* Nether heat: shallow water boils away into steam. */
            for (int k = 0; k < 4; k++) {
                uint64_t r = rand_u64(ctx);
                int32_t x = (int32_t)pi->x + (int)(r % 13) - 6;
                int32_t z = (int32_t)pi->z + (int)((r >> 16) % 13) - 6;
                int32_t y = (int32_t)pi->y + (int)((r >> 32) % 5) - 2;
                uint32_t st = 0;
                if (get_block(ctx, g.nether, x, y, z, &st) < 0) continue;
                char f[200], b[64];
                if (!get_state_name(ctx, st, f, sizeof(f))) continue;
                state_base(f, b, sizeof(b));
                if (!is_water_base(b)) continue;
                if (rand_chance(ctx, 4)) {
                    set_block(ctx, g.nether, x, y, z, g.air,
                              CALCITE_V1_BLOCK_UPDATE_CLIENTS | CALCITE_V1_BLOCK_UPDATE_NEIGHBORS | CALCITE_V1_BLOCK_UPDATE_SUPPRESS_DROPS);
                    particles_at(ctx, g.nether, g.particle_smoke, x + 0.5, y + 1.2, z + 0.5, 6);
                }
            }
        }
        if (in_overworld && g.en_seasons && season == SEASON_SUMMER && g.en_fires && g.tick % 200 == 50 && g.overworld) {
            /* lightning ignition during summer thunderstorms */
            CalciteV1WorldState ws2;
            if (calcite_v1_world_state(ctx, g.overworld, (uint8_t *)&ws2, sizeof(ws2)) >= 0 &&
                ((ws2.flags & CALCITE_V1_WORLD_FLAG_THUNDERING) || rand_chance(ctx, 12))) {
                int32_t tx = (int32_t)pi->x + (int)(rand_u64(ctx) % 25) - 12;
                int32_t tz = (int32_t)pi->z + (int)(rand_u64(ctx) % 25) - 12;
                int32_t top = 0;
                if (find_surface(ctx, g.overworld, tx, tz, &top)) {
                    uint32_t st = 0;
                    char full[200], b[64];
                    if (get_block(ctx, pi->world, tx, top - 1, tz, &st) >= 0 &&
                        get_state_name(ctx, st, full, sizeof(full)) && (state_base(full, b, sizeof(b)), strcmp(b, "short_grass") == 0 || strcmp(b, "short_dry_grass") == 0 || strcmp(b, "tall_grass") == 0 || strcmp(b, "tall_dry_grass") == 0)) {
                        if (!lightning_rod_nearby(ctx, pi->world, tx, top, tz)) {
                            ignite_fire(ctx, pi->world, tx, top, tz);
                            sound_at(ctx, pi->world, g.sound_thunder, tx, top, tz, 1.0f, 1.0f);
                        }
                    }
                }
            }
        }
    }
    if (g.en_fires && g.tick % 20 == 0 && g.overworld && g.chunk_count > 0) fire_tick(ctx, g.overworld, wx, wz);
    if (g.packs_tries < 8 && g.tick >= 40 && g.tick % 600 == 40) {
        g.packs_tries++;
        publish_packs(ctx);
    }
    if (g.tick % 600 == 0 && g.dirty) save_state(ctx);
#ifdef RC_SIM_PROBE
    if (g.timelapse_left > 0) { char p[4]; char m[64]; int v=(int)(uintptr_t)(const void*)p; snprintf(m,sizeof(m),"RCEND tick=%d sp=%d",(int)g.tick,v); calcite_v1_log(ctx, CALCITE_V1_LOG_LEVEL_INFO,(const uint8_t*)m,strlen(m)); }
#endif
}

CALCITE_V1_EXPORT uint32_t calcite_v1_plugin_abi(void) { return CALCITE_V1_ABI_VERSION; }

CALCITE_V1_EXPORT int32_t calcite_v1_on_load(uint64_t ctx) {
    memset(&g, 0, sizeof(g));
    set_defaults();
    g.season_anchor = 13; /* new worlds start in late summer */
    g.wind_deg = 270.0;
    g.wind_base = 0.22;
    g.timelapse_left = 0;
    resolve_world_assets(ctx);
    calcite_v1_config_write_default(ctx, (const uint8_t *)DEFAULT_CONFIG, strlen(DEFAULT_CONFIG));
    calcite_v1_permission_register(ctx, (const uint8_t *)"trueseason.use", 14, CALCITE_V1_PERMISSION_DEFAULT_OP_LEVEL_2);
    uint8_t spec[512];
    size_t slen = 0;
    uint64_t cmd = 0;
    if (build_cmd_spec(spec, sizeof(spec), &slen, "season") == 0) {
        int32_t rc = calcite_v1_command_register(ctx, spec, slen, &cmd);
        if (rc < 0) return rc;
    }
    const uint32_t events[] = {
        CALCITE_V1_EVENT_TICK_START,
        CALCITE_V1_EVENT_BLOCK_BREAK,
        CALCITE_V1_EVENT_PROJECTILE_LAUNCH,
        CALCITE_V1_EVENT_PLAYER_JOIN,
    };
    static uint64_t subs[8];
    for (size_t i = 0; i < sizeof(events) / sizeof(events[0]); i++) {
        int32_t rc = calcite_v1_event_subscribe(ctx, events[i], CALCITE_V1_PRIORITY_NORMAL, &subs[i]);
        if (rc < 0) return rc;
    }
    return 0;
}

CALCITE_V1_EXPORT int32_t calcite_v1_on_unload(uint64_t ctx) {
    if (g.loaded && g.dirty) save_state(ctx);
    return 0;
}

CALCITE_V1_EXPORT int32_t calcite_v1_on_call(uint64_t ctx, uint32_t kind, uint64_t target, uint32_t input_len) {
    (void)input_len;
    /* The host does not restore __stack_pointer (wasm global 0) between calls.
       A wasm trap unwinds without running epilogues, so SP leaks downward and a
       later call can underflow the 64 KiB stack and cascade. If we were entered
       with SP below the healthy baseline, restore it to the stack base (0x10000)
       before doing any work. This is safe: when SP is leaked-low, this frame sits
       below the reset base, so the fresh call chain cannot overlap it. */
    {
        char rc_sp[1];
        int rc_spv = (int)(uintptr_t)(const void *)rc_sp;
        if (rc_spv < 65000) {
            __asm__ volatile("i32.const 65536\nglobal.set __stack_pointer");
        }
    }
#ifdef RC_SP_PROBE
    {
        static int32_t s_spn = 0;
        char probe[4];
        int spval = (int)(uintptr_t)(const void *)probe;
        s_spn++;
        if ((s_spn & 127) == 1 || spval < 0xC000 || g.timelapse_left > 0) {
            char m[96];
            snprintf(m, sizeof(m), "RCSP n=%d tick=%d sp=%d kind=%d", (int)s_spn, (int)g.tick, spval, (int)kind);
            calcite_v1_log(ctx, CALCITE_V1_LOG_LEVEL_INFO, (const uint8_t *)m, strlen(m));
        }
    }
#endif
    if (kind == CALCITE_V1_CALL_KIND_COMMAND) {
        cmd_season(ctx);
        return 0;
    }
    if (kind == CALCITE_V1_CALL_KIND_CALLBACK) {
        refresh_packs_list(ctx);
        return 0;
    }
    if (kind != CALCITE_V1_CALL_KIND_EVENT) return 0;
    if (target == CALCITE_V1_EVENT_TICK_START) {
        global_tick(ctx);
    } else if (target == CALCITE_V1_EVENT_BLOCK_BREAK) {
        on_block_break(ctx);
    } else if (target == CALCITE_V1_EVENT_PROJECTILE_LAUNCH) {
        on_projectile_launch(ctx);
    } else if (target == CALCITE_V1_EVENT_PLAYER_JOIN) {
        on_player_join(ctx);
    }
    return 0;
}
