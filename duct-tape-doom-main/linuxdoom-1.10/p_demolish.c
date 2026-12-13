/* [personal] Procedural corner demolition.
 *
 * At level start a deterministic handful of small, shallow chips is carved into
 * convex wall corners (pillar edges, doorway/passage jambs) and a few stair
 * edges, so the level looks battle-worn. It uses the solid-map destruction
 * (SV_Carve in platform/solid_runtime.cpp), so it only exists with -solidmaps
 * and Breakable surfaces on.
 *
 * Gameplay rules: chips only remove material, never more than ~8 units, and only
 * where solid backing stays behind them, so no opening, shortcut or blocked path
 * can appear. Nothing within 96 units of a line with a special, tag or secret
 * flag, or of a line bordering a tagged/moving/secret sector (doors, lifts,
 * switches, teleporters, exits, crushers), nothing in narrow passages (< 96
 * units of air in front of either face) and never on door, switch, step,
 * computer, light or similar textures.
 *
 * Determinism: the seed is FNV-1a over the map's THINGS, LINEDEFS, SIDEDEFS,
 * VERTEXES and SECTORS lumps (same as autodetail's mapHash) and all selection
 * uses integer hashes, so a map always gets the same chips.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "doomstat.h"
#include "p_local.h"
#include "p_digwall.h"
#include "p_solid.h"
#include "r_state.h"
#include "r_data.h"
#include "w_wad.h"
#include "z_zone.h"
#include "m_argv.h"

extern int numtextures;
extern int p_breakablewalls;

int p_autodemolish = 1;        /* Settings::autoDemolish */
int p_autodemolish_amount = 1; /* 1 subtle, 2 moderate, 3 heavy */

static unsigned fnv(unsigned h, const unsigned char *p, int n)
{
    int i;
    for (i = 0; i < n; ++i) h = (h ^ p[i]) * 16777619u;
    return h;
}
static unsigned mix(unsigned x)
{
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}
static unsigned rnd(unsigned seed, unsigned a, unsigned b)
{
    return mix(seed ^ (a * 2654435761u) ^ (b * 0x9e3779b9u));
}

/* Texture weight in percent: 0 = never chip. Classes follow
 * data/texture-classes.json (DOOM.WAD): stone/cement/marble/hell stone chip
 * most, brown metal normally, clean tech panels and wood less, flesh rarely. */
static int TextureWeight(int texture)
{
    static const struct { const char *prefix; int weight; } table[] = {
        /* Never: functional or special-looking surfaces. */
        {"SW1", 0}, {"SW2", 0}, {"DOOR", 0}, {"BIGDOOR", 0}, {"EXIT", 0},
        {"ICKDOOR", 0}, {"PLAT", 0}, {"STEP", 0}, {"LITE", 0}, {"COMP", 0},
        {"PLANET", 0}, {"SKY", 0}, {"FIRE", 0}, {"CRAT", 0}, {"MIDGRATE", 0},
        {"MIDBRN", 0}, {"MIDVINE", 0}, {"AASTINKY", 0}, {"BRNBIG", 0},
        {"BRNSMAL", 0}, {"SUPPORT", 0}, {"NUKEDGE", 0}, {"NUKE24", 0},
        {"POIS", 0}, {"BRNPOIS", 0}, {"CEMPOIS", 0}, {"GRAYPOIS", 0},
        {"NUKEPOIS", 0}, {"SLADPOIS", 0}, {"STONPOIS", 0}, {"PIPE", 0},
        {"BROWNPIP", 0}, {"TEKWALL", 0},
        /* Flesh and skin do not chip like masonry. */
        {"SKIN", 25}, {"SKSNAKE", 25}, {"SKSPINE", 25}, {"SKULWAL", 25},
        {"BLOD", 25}, {"SP_DUDE", 25}, {"SP_FACE", 25},
        /* Masonry. */
        {"STONE", 160}, {"STONGARG", 160}, {"GRAYVINE", 160}, {"CEMENT", 160},
        {"MARB", 150}, {"GST", 160}, {"REDWALL", 150}, {"ROCKRED", 160},
        {"SP_HOT", 150}, {"SP_ROCK", 160}, {"ASHWALL", 160}, {"BROVINE", 130},
        {"WOOD", 70},
        /* Metal / industrial. */
        {"BROWN", 110}, {"METAL", 90}, {"SLAD", 110}, {"NUKESLAD", 100},
        /* Clean tech base panels. */
        {"STAR", 60}, {"GRAY", 70}, {"SHAWN", 50}, {"ICKWALL", 60},
    };
    char name[9];
    int i;
    if (texture <= 0 || texture >= numtextures) return 0;
    R_TextureName(texture, name);
    name[8] = 0;
    for (i = 0; i < (int)(sizeof(table) / sizeof(table[0])); ++i)
        if (!strncmp(name, table[i].prefix, strlen(table[i].prefix))) return table[i].weight;
    return 100;
}

static int Unit(fixed_t x) { return x >> FRACBITS; }

/* Lines that block movement in a passage-width test. */
static int Blocking(const line_t *l)
{
    int lo, hi;
    if (!l->backsector || (l->flags & ML_BLOCKING)) return 1;
    lo = l->frontsector->floorheight > l->backsector->floorheight ? l->frontsector->floorheight : l->backsector->floorheight;
    hi = l->frontsector->ceilingheight < l->backsector->ceilingheight ? l->frontsector->ceilingheight : l->backsector->ceilingheight;
    if (Unit(hi - lo) < 56) return 1;
    return abs(Unit(l->frontsector->floorheight - l->backsector->floorheight)) > 24;
}

/* Integer orientation tests on map-unit coordinates. */
static long long Cross(long long ax, long long ay, long long bx, long long by, long long cx, long long cy)
{
    return (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
}
static int SegmentsCross(long long ax, long long ay, long long bx, long long by,
                         long long cx, long long cy, long long dx, long long dy)
{
    long long d1 = Cross(cx, cy, dx, dy, ax, ay), d2 = Cross(cx, cy, dx, dy, bx, by);
    long long d3 = Cross(ax, ay, bx, by, cx, cy), d4 = Cross(ax, ay, bx, by, dx, dy);
    return ((d1 > 0 && d2 < 0) || (d1 < 0 && d2 > 0)) && ((d3 > 0 && d4 < 0) || (d3 < 0 && d4 > 0));
}
/* Air test: the segment from (ax,ay) to (bx,by) crosses no blocking line other than skip. */
static int ClearPath(int ax, int ay, int bx, int by, const line_t *skipA, const line_t *skipB)
{
    int i;
    int minx = ax < bx ? ax : bx, maxx = ax > bx ? ax : bx, miny = ay < by ? ay : by, maxy = ay > by ? ay : by;
    for (i = 0; i < numlines; ++i) {
        const line_t *l = &lines[i];
        int x1, y1, x2, y2;
        if (l == skipA || l == skipB || l->frontsector == l->backsector || !Blocking(l)) continue;
        x1 = Unit(l->v1->x); y1 = Unit(l->v1->y); x2 = Unit(l->v2->x); y2 = Unit(l->v2->y);
        if ((x1 < minx && x2 < minx) || (x1 > maxx && x2 > maxx) || (y1 < miny && y2 < miny) || (y1 > maxy && y2 > maxy)) continue;
        if (SegmentsCross(ax, ay, bx, by, x1, y1, x2, y2)) return 0;
    }
    return 1;
}
/* Squared distance (map units) from a point to a line segment, integer. */
static long long SegmentDistance2(int px, int py, const line_t *l)
{
    long long ax = Unit(l->v1->x), ay = Unit(l->v1->y), dx = Unit(l->v2->x) - ax, dy = Unit(l->v2->y) - ay;
    long long len = dx * dx + dy * dy, t = (px - ax) * dx + (py - ay) * dy, ex, ey;
    if (len <= 0 || t <= 0) { ex = px - ax; ey = py - ay; }
    else if (t >= len) { ex = px - ax - dx; ey = py - ay - dy; }
    else { ex = (px - ax) * len - t * dx; ey = (py - ay) * len - t * dy; return (ex * ex + ey * ey) / (len * len); }
    return ex * ex + ey * ey;
}

static char *movingSector;
static line_t **hotLines;
static int hotCount;

static int NearHot(int x, int y, int distance)
{
    int i;
    long long d2 = (long long)distance * distance;
    for (i = 0; i < hotCount; ++i) if (SegmentDistance2(x, y, hotLines[i]) < d2) return 1;
    return 0;
}
static int SectorOk(const sector_t *s)
{
    return s && !movingSector[s - sectors] && s->ceilingheight > s->floorheight;
}

typedef struct {
    int vertex, score, wedge;     /* wedge in degrees */
    const line_t *a, *b;          /* a: solid on its CCW side, b: solid on its CW side */
    float ax, ay, bx, by;         /* unit directions from the vertex along a and b */
    int zlo, zhi, weight;
} corner_t;

typedef struct { const line_t *line; int score, weight; } stair_t;

static int CompareCorner(const void *a, const void *b)
{
    const corner_t *x = a, *y = b;
    return x->score != y->score ? (x->score < y->score ? -1 : 1) : x->vertex - y->vertex;
}
static int CompareStair(const void *a, const void *b)
{
    const stair_t *x = a, *y = b;
    return x->score != y->score ? (x->score < y->score ? -1 : 1) : (int)(x->line - y->line);
}

typedef struct { const line_t *line; double angle; int start; } spoke_t;
static int CompareSpoke(const void *a, const void *b)
{
    const spoke_t *x = a, *y = b;
    return x->angle < y->angle ? -1 : x->angle > y->angle ? 1 : (int)(x->line - y->line);
}

/* [personal] Chips carved this level, for stone debris (scene3d/detail_props_stone.inc). */
typedef struct { float x, y, ox, oy, z; int texture; } chip_t;
static chip_t chips[256];
static int chipCount;
static unsigned chipSerial;
int P_DemolishChipCount(void) { return chipCount; }
unsigned P_DemolishChipSerial(void) { return chipSerial; }
int P_DemolishChip(int index, float *x, float *y, float *outx, float *outy, float *z, int *texture)
{
    if (index < 0 || index >= chipCount) return 0;
    *x = chips[index].x; *y = chips[index].y; *outx = chips[index].ox; *outy = chips[index].oy;
    *z = chips[index].z; *texture = chips[index].texture;
    return 1;
}

/* Cuts accepted by SV_Carve that already existed (a loaded save holds them). */
static int presentCuts;
static int Carve(const float point[6], float radius, float depth, float stretch)
{
    int result = SV_Carve(point, radius, depth, stretch);
    if (result == 2) ++presentCuts;
    return result != 0;
}

/* Solid backing of at least `need` units at (x,y,z). */
static int Backed(float x, float y, float z, float need)
{
    return SV_SolidDepth(x, y, z) >= need;
}

static int CarveCorner(const corner_t *c, unsigned seed, int amount)
{
    const vertex_t *v = &vertexes[c->vertex];
    float vx = (float)Unit(v->x), vy = (float)Unit(v->y);
    float bx = c->ax + c->bx, by = c->ay + c->by, n = (float)sqrt(bx * bx + by * by);
    float half = (float)sin(c->wedge * 3.14159265 / 360.0);
    unsigned h = rnd(seed, (unsigned)c->vertex, 11);
    int blasts = 1 + (int)((h >> 4) % (unsigned)(amount >= 3 ? 3 : 2)), made = 0, k;
    /* Heights: knee, hip or shoulder band, jittered, kept clear of every
       incident floor and ceiling so no floor/ceiling is ever touched. */
    static const int bands[3] = {26, 42, 58};
    int z = c->zlo + bands[(h >> 8) % 3] + (int)((h >> 12) % 13) - 6;
    if (n < .01f) return 0;
    bx /= n; by /= n;
    for (k = 0; k < blasts; ++k) {
        unsigned hk = rnd(seed, (unsigned)c->vertex, 20 + (unsigned)k);
        float radius = (float)(6 + (int)(hk % 5)) - (k ? 1.5f : 0.f);   /* 6..10, smaller secondaries */
        float depth = (float)(4 + (int)((hk >> 4) % 3)) - (k ? 1.f : 0.f); /* 4..6 */
        float stretch = .7f + .1f * (float)((hk >> 8) % 4);
        int zk = z + (k ? (int)(((hk >> 12) & 1) ? radius + 2 : -(radius + 2)) : 0);
        float point[6];
        if (amount >= 3) { radius += 1.5f; depth += 1.f; }
        if (zk - radius - 8 < c->zlo || zk + radius + 8 > c->zhi) continue;
        /* Solid behind the whole chip: along the bisector and behind each face
           at the chip's reach, at its top, middle and bottom. Thin walls,
           window frames and small trims are skipped. */
        {
            int dz, ok = 1;
            float ina_x = -c->ay, ina_y = c->ax, inb_x = c->by, inb_y = -c->bx;
            for (dz = -1; dz <= 1 && ok; ++dz) {
                float zz = (float)zk + dz * radius;
                float reach = depth + 12;
                ok = Backed(vx + bx * reach, vy + by * reach, zz, reach * half - 2)
                  && Backed(vx + c->ax * (radius + 2) + ina_x * (depth + 6), vy + c->ay * (radius + 2) + ina_y * (depth + 6), zz, depth + 2)
                  && Backed(vx + c->bx * (radius + 2) + inb_x * (depth + 6), vy + c->by * (radius + 2) + inb_y * (depth + 6), zz, depth + 2)
                  && SV_SolidDepth(vx - bx * 2, vy - by * 2, zz) < -1;
            }
            if (!ok) continue;
        }
        point[0] = vx; point[1] = vy; point[2] = (float)zk;
        point[3] = -bx; point[4] = -by; point[5] = 0;
        if (Carve(point, radius, depth, stretch)) {
            ++made;
            if (k == 0 && chipCount < (int)(sizeof(chips) / sizeof(chips[0]))) {
                chip_t *r = &chips[chipCount++];
                r->x = vx; r->y = vy; r->ox = -bx; r->oy = -by; r->z = (float)zk;
                r->texture = sides[c->a->sidenum[0]].midtexture;
                ++chipSerial;
            }
            if (M_CheckParm((char *)"-demolishlog"))
                printf("autodemolish: corner v%d at %.0f %.0f z %d (floor %d) wedge %d r %.1f d %.1f out %.2f %.2f\n",
                       c->vertex, vx, vy, zk, c->zlo, c->wedge, radius, depth, -bx, -by);
        }
    }
    return made;
}

static int CarveStair(const stair_t *s, unsigned seed)
{
    const line_t *l = s->line;
    sector_t *lowS, *highS;
    int x1 = Unit(l->v1->x), y1 = Unit(l->v1->y), dx = Unit(l->v2->x) - x1, dy = Unit(l->v2->y) - y1;
    float len = (float)sqrt((double)dx * dx + (double)dy * dy), nx, ny, t, ex, ey, ez, point[6];
    unsigned h = rnd(seed, (unsigned)(l - lines), 31);
    if (len < 1) return 0;
    /* Front is the right side of v1->v2: right normal (dy,-dx). */
    if (l->frontsector->floorheight < l->backsector->floorheight) {
        lowS = l->frontsector; highS = l->backsector; nx = dy / len; ny = -dx / len;
    } else {
        lowS = l->backsector; highS = l->frontsector; nx = -dy / len; ny = dx / len;
    }
    (void)lowS;
    t = (24 + (float)(h % 1000) / 1000.f * (len - 48)) / len;
    ex = x1 + dx * t; ey = y1 + dy * t; ez = (float)Unit(highS->floorheight);
    /* Backing: the step behind the edge must be solid for more than the chip. */
    if (!Backed(ex - nx * 10, ey - ny * 10, ez - 6, 4)) return 0;
    point[0] = ex; point[1] = ey; point[2] = ez;
    point[3] = nx * .7071f; point[4] = ny * .7071f; point[5] = .7071f;
    if (!Carve(point, 6.f, 3.5f, .8f)) return 0;
    if (M_CheckParm((char *)"-demolishlog"))
        printf("autodemolish: stair line %d at %.0f %.0f z %.0f out %.2f %.2f\n", (int)(l - lines), ex, ey, ez, nx, ny);
    return 1;
}

void P_AutoDemolish(void)
{
    static const int parts[5] = {ML_THINGS, ML_LINEDEFS, ML_SIDEDEFS, ML_VERTEXES, ML_SECTORS};
    unsigned seed = 2166136261u;
    int i, j, amount, candidates = 0, chosenCorners = 0, chosenStairs = 0, cuts = 0, stairCandidates = 0;
    int *count, *first, *list;
    corner_t *corners;
    stair_t *stairs;
    clock_t started = clock();
    char mapname[9];
    int lumpnum;

    chipCount = 0; ++chipSerial;
    if (!p_autodemolish || !SV_MapMode() || netgame || demoplayback || demorecording) return;
    if (!SV_Active() || !p_breakablewalls || numvertexes <= 0 || numlines <= 0) return;
    if (gamemode == commercial) snprintf(mapname, sizeof(mapname), "MAP%02d", gamemap);
    else snprintf(mapname, sizeof(mapname), "E%dM%d", gameepisode, gamemap);
    lumpnum = W_CheckNumForName(mapname);
    if (lumpnum < 0) return;
    presentCuts = 0;
    amount = p_autodemolish_amount < 1 ? 1 : p_autodemolish_amount > 3 ? 3 : p_autodemolish_amount;

    for (i = 0; i < 5; ++i) {
        int length = W_LumpLength(lumpnum + parts[i]);
        if (length > 0) seed = fnv(seed, (const unsigned char *)W_CacheLumpNum(lumpnum + parts[i], PU_CACHE), length);
    }

    /* Moving/protected sectors: tagged (lifts, doors, crushers, teleport
       targets), with a thinker, secret, or the back of a special line (manual doors). */
    movingSector = calloc(numsectors, 1);
    hotLines = malloc(sizeof(*hotLines) * numlines);
    count = calloc(numvertexes, sizeof(int));
    first = calloc(numvertexes + 1, sizeof(int));
    list = malloc(sizeof(int) * numlines * 2);
    corners = malloc(sizeof(*corners) * numvertexes);
    stairs = malloc(sizeof(*stairs) * numlines);
    if (!movingSector || !hotLines || !count || !first || !list || !corners || !stairs) goto done;
    for (i = 0; i < numsectors; ++i)
        if (sectors[i].tag || sectors[i].specialdata || sectors[i].special == 9) movingSector[i] = 1;
    for (i = 0; i < numlines; ++i)
        if (lines[i].special && lines[i].backsector) movingSector[lines[i].backsector - sectors] = 1;
    hotCount = 0;
    for (i = 0; i < numlines; ++i) {
        const line_t *l = &lines[i];
        if (l->special || l->tag || (l->flags & ML_SECRET) || movingSector[l->frontsector - sectors]
            || (l->backsector && movingSector[l->backsector - sectors]))
            hotLines[hotCount++] = &lines[i];
    }

    /* Vertex -> incident lines. */
    for (i = 0; i < numlines; ++i) { count[lines[i].v1 - vertexes]++; count[lines[i].v2 - vertexes]++; }
    for (i = 0; i < numvertexes; ++i) first[i + 1] = first[i] + count[i];
    memset(count, 0, sizeof(int) * numvertexes);
    for (i = 0; i < numlines; ++i) {
        int a = (int)(lines[i].v1 - vertexes), b = (int)(lines[i].v2 - vertexes);
        list[first[a] + count[a]++] = i; list[first[b] + count[b]++] = i;
    }

    /* Convex corners: an angular wedge around a vertex bounded by two
       one-sided lines whose void sides both face into it. */
    for (i = 0; i < numvertexes; ++i) {
        spoke_t spokes[8];
        int n = 0, bad = 0, s;
        const vertex_t *v = &vertexes[i];
        int vx = Unit(v->x), vy = Unit(v->y);
        if (count[i] < 2 || count[i] > 8) continue;
        for (j = 0; j < count[i]; ++j) {
            const line_t *l = &lines[list[first[i] + j]];
            const vertex_t *o;
            if (l->frontsector == l->backsector) continue;
            if (l->special || l->tag || (l->flags & ML_SECRET) || !SectorOk(l->frontsector)
                || (l->backsector && !SectorOk(l->backsector))) { bad = 1; break; }
            o = l->v1 == v ? l->v2 : l->v1;
            spokes[n].line = l; spokes[n].start = l->v1 == v;
            spokes[n].angle = atan2((double)Unit(o->y) - vy, (double)Unit(o->x) - vx);
            ++n;
        }
        if (bad || n < 2) continue;
        qsort(spokes, n, sizeof(spokes[0]), CompareSpoke);
        for (s = 0; s < n; ++s) {
            const spoke_t *a = &spokes[s], *b = &spokes[(s + 1) % n];
            double wedge = b->angle - a->angle;
            int degrees, zlo = -100000, zhi = 100000, k, weight, wa, wb;
            corner_t *c;
            if (wedge <= 0) wedge += 2 * 3.14159265358979;
            degrees = (int)(wedge * 180 / 3.14159265358979 + .5);
            if (a->line->backsector || b->line->backsector || !a->start || b->start) continue;
            if (degrees < 40 || degrees > 140) continue;
            /* Both faces long enough for the chip to read as a corner. */
            if (P_AproxDistance(a->line->dx, a->line->dy) < 24 * FRACUNIT
                || P_AproxDistance(b->line->dx, b->line->dy) < 24 * FRACUNIT) continue;
            for (k = 0; k < n; ++k) {
                const line_t *l = spokes[k].line;
                int f = Unit(l->frontsector->floorheight), c2 = Unit(l->frontsector->ceilingheight);
                if (f > zlo) zlo = f;
                if (c2 < zhi) zhi = c2;
                if (l->backsector) {
                    f = Unit(l->backsector->floorheight); c2 = Unit(l->backsector->ceilingheight);
                    if (f > zlo) zlo = f;
                    if (c2 < zhi) zhi = c2;
                }
            }
            if (zhi - zlo < 72) continue;
            wa = TextureWeight(sides[a->line->sidenum[0]].midtexture);
            wb = TextureWeight(sides[b->line->sidenum[0]].midtexture);
            weight = wa < wb ? wa : wb;
            if (!weight) continue;
            if (NearHot(vx, vy, 96)) continue;
            {
                /* At least 96 units of open air in front of both faces and
                   along the outward bisector: no chips in narrow passages. */
                double ax = cos(a->angle), ay = sin(a->angle), bx = cos(b->angle), by = sin(b->angle);
                double ox = -(ax + bx), oy = -(ay + by), on = sqrt(ox * ox + oy * oy);
                if (on < .01) continue;
                ox /= on; oy /= on;
                if (!ClearPath(vx + (int)(ax * 8 + ay * 2), vy + (int)(ay * 8 - ax * 2),
                               vx + (int)(ax * 8 + ay * 96), vy + (int)(ay * 8 - ax * 96), a->line, b->line)
                    || !ClearPath(vx + (int)(bx * 8 - by * 2), vy + (int)(by * 8 + bx * 2),
                                  vx + (int)(bx * 8 - by * 96), vy + (int)(by * 8 + bx * 96), a->line, b->line)
                    || !ClearPath(vx + (int)(ox * 2), vy + (int)(oy * 2), vx + (int)(ox * 96), vy + (int)(oy * 96), a->line, b->line))
                    continue;
            }
            c = &corners[candidates++];
            c->vertex = i; c->wedge = degrees; c->a = a->line; c->b = b->line;
            c->ax = (float)cos(a->angle); c->ay = (float)sin(a->angle);
            c->bx = (float)cos(b->angle); c->by = (float)sin(b->angle);
            c->zlo = zlo; c->zhi = zhi; c->weight = weight;
            /* Lower score = chosen first; texture weight biases it. */
            c->score = (int)((rnd(seed, (unsigned)i, 1) & 0xffff) * 100 / (unsigned)weight);
            break; /* one corner per vertex */
        }
    }

    /* Stair edges: a plain riser of 10-24 units between two static, solid,
       diggable floors, long enough to chip away from its ends. */
    for (i = 0; i < numlines; ++i) {
        const line_t *l = &lines[i];
        int rise, lowCeil, highFloor, mx, my, weight;
        if (!l->backsector || l->frontsector == l->backsector || l->special || l->tag
            || (l->flags & (ML_SECRET | ML_BLOCKING))) continue;
        if (!SectorOk(l->frontsector) || !SectorOk(l->backsector)) continue;
        rise = abs(Unit(l->frontsector->floorheight - l->backsector->floorheight));
        if (rise < 10 || rise > 24) continue;
        if (P_AproxDistance(l->dx, l->dy) < 64 * FRACUNIT) continue;
        highFloor = Unit(l->frontsector->floorheight > l->backsector->floorheight ? l->frontsector->floorheight : l->backsector->floorheight);
        lowCeil = Unit(l->frontsector->ceilingheight < l->backsector->ceilingheight ? l->frontsector->ceilingheight : l->backsector->ceilingheight);
        if (lowCeil - highFloor < 64) continue;
        if (!P_GlobalDigSolidFlat((int)(l->frontsector - sectors), 0) || !P_GlobalDigSolidFlat((int)(l->backsector - sectors), 0)) continue;
        if (l->frontsector->floorpic == skyflatnum || l->backsector->floorpic == skyflatnum) continue;
        weight = TextureWeight(l->frontsector->floorheight < l->backsector->floorheight
                                   ? sides[l->sidenum[0]].bottomtexture : sides[l->sidenum[1]].bottomtexture);
        if (!weight) weight = 60; /* STEP* risers: allowed on the edge, rarely */
        mx = (Unit(l->v1->x) + Unit(l->v2->x)) / 2; my = (Unit(l->v1->y) + Unit(l->v2->y)) / 2;
        if (NearHot(mx, my, 96)) continue;
        stairs[stairCandidates].line = l; stairs[stairCandidates].weight = weight;
        stairs[stairCandidates].score = (int)((rnd(seed, (unsigned)i, 2) & 0xffff) * 100 / (unsigned)weight);
        ++stairCandidates;
    }

    qsort(corners, candidates, sizeof(*corners), CompareCorner);
    qsort(stairs, stairCandidates, sizeof(*stairs), CompareStair);
    {
        /* Subtle: about one eligible corner in three (texture-weighted), capped by map size. */
        static const int share[4] = {0, 30, 55, 85};      /* percent of candidates */
        static const int capScale[4] = {0, 10, 20, 35};   /* per 100 lines */
        int cap = numlines * capScale[amount] / 100, want, wantStairs;
        if (cap < 6) cap = 6;
        if (cap > 60 * amount) cap = 60 * amount;
        want = candidates * share[amount] / 100;
        if (want > cap) want = cap;
        wantStairs = stairCandidates * share[amount] / 300;
        if (wantStairs > cap / 4) wantStairs = cap / 4;
        for (i = 0; i < candidates && chosenCorners < want; ++i) {
            int made;
            /* Space chips apart: at most one per 128 units. */
            int vx = Unit(vertexes[corners[i].vertex].x), vy = Unit(vertexes[corners[i].vertex].y), clash = 0;
            for (j = 0; j < i && !clash; ++j) if (corners[j].weight < 0) {
                int dx = vx - Unit(vertexes[corners[j].vertex].x), dy = vy - Unit(vertexes[corners[j].vertex].y);
                if (dx * dx + dy * dy < 128 * 128) clash = 1;
            }
            if (clash) continue;
            made = CarveCorner(&corners[i], seed, amount);
            if (made) { cuts += made; ++chosenCorners; corners[i].weight = -1; }
        }
        for (i = 0; i < stairCandidates && chosenStairs < wantStairs; ++i) {
            int made = CarveStair(&stairs[i], seed);
            if (made) { cuts += made; ++chosenStairs; }
        }
    }
    printf("autodemolish: map seed %08x, %d chips at corners (%d candidates), %d at stair edges (%d candidates), %d cuts (%d already present), %.1f ms\n",
           seed, chosenCorners, candidates, chosenStairs, stairCandidates, cuts, presentCuts,
           (double)(clock() - started) * 1000.0 / CLOCKS_PER_SEC);
done:
    free(movingSector); movingSector = NULL;
    free(hotLines); hotLines = NULL; hotCount = 0;
    free(count); free(first); free(list); free(corners); free(stairs);
}
