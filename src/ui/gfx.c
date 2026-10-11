#include "gfx.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#define TEXT_SLOTS 2048
#define TEXT_PROBE 8

const Theme THEMES[THEME_COUNT] = {
    { N_("White"),
      { 255, 255, 255, 255 }, { 0, 0, 0, 255 }, { 249, 249, 251, 255 }, { 0, 0, 0, 255 },
      { 138, 138, 142, 255 }, { 0, 122, 255, 255 }, { 216, 216, 220, 255 }, { 204, 228, 255, 255 },
      { 242, 242, 247, 255 }, { 249, 249, 251, 255 }, { 228, 228, 233, 255 }, { 255, 255, 255, 255 } },
    { N_("Sepia"),
      { 246, 238, 220, 255 }, { 60, 44, 28, 255 }, { 236, 225, 200, 255 }, { 60, 44, 28, 255 },
      { 128, 108, 84, 255 }, { 160, 84, 20, 255 }, { 216, 202, 172, 255 }, { 232, 208, 160, 255 },
      { 232, 220, 194, 255 }, { 246, 238, 220, 255 }, { 236, 212, 170, 255 }, { 250, 244, 230, 255 } },
    { N_("Green"),
      { 206, 230, 200, 255 }, { 28, 46, 28, 255 }, { 190, 216, 184, 255 }, { 28, 46, 28, 255 },
      { 82, 108, 80, 255 }, { 30, 104, 64, 255 }, { 168, 196, 162, 255 }, { 160, 204, 168, 255 },
      { 188, 214, 182, 255 }, { 210, 233, 204, 255 }, { 170, 210, 172, 255 }, { 220, 238, 214, 255 } },
    { N_("Black"),
      { 28, 28, 30, 255 }, { 235, 235, 240, 255 }, { 22, 22, 24, 255 }, { 255, 255, 255, 255 },
      { 152, 152, 159, 255 }, { 10, 132, 255, 255 }, { 56, 56, 58, 255 }, { 20, 64, 110, 255 },
      { 0, 0, 0, 255 }, { 22, 22, 24, 255 }, { 44, 44, 48, 255 }, { 28, 28, 30, 255 } },
};

const SDL_Color HL_RGB[HL_COLORS] = {
    { 255, 226, 92, 255 },
    { 128, 196, 255, 255 },
    { 255, 150, 196, 255 },
    { 255, 170, 80, 255 },
};

const char *const HL_NAMES[HL_COLORS] = { N_("Yellow"), N_("Blue"), N_("Pink"), N_("Orange") };

typedef struct {
    uint64_t key;
    SDL_Texture *tex;
    int w, h;
    unsigned stamp;
} TextSlot;

static TextSlot cache[TEXT_SLOTS];
static unsigned cache_tick;

void gfx_fill(int x, int y, int w, int h, SDL_Color c)
{
    SDL_SetRenderDrawBlendMode(app.ren, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(app.ren, c.r, c.g, c.b, 255);
    SDL_Rect r = { x, y, w, h };
    SDL_RenderFillRect(app.ren, &r);
}

void gfx_fill_a(int x, int y, int w, int h, SDL_Color c, Uint8 alpha)
{
    SDL_SetRenderDrawBlendMode(app.ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(app.ren, c.r, c.g, c.b, alpha);
    SDL_Rect r = { x, y, w, h };
    SDL_RenderFillRect(app.ren, &r);
}

void gfx_frame(int x, int y, int w, int h, int t, SDL_Color c)
{
    gfx_fill(x, y, w, t, c);
    gfx_fill(x, y + h - t, w, t, c);
    gfx_fill(x, y, t, h, c);
    gfx_fill(x + w - t, y, t, h, c);
}

#define AA 1.0f
#define VMAX 2048

static SDL_Vertex vb[VMAX];
static int ib[VMAX * 6];
static float pts[VMAX];
static int round_caps;

typedef struct {
    int r, blur;
    SDL_Texture *tex;
    int size;
    unsigned stamp;
} ShadowTex;

static ShadowTex shadows[24];
static unsigned shadow_tick;

static SDL_Vertex vtx(float x, float y, SDL_Color c)
{
    SDL_Vertex v;
    v.position.x = x;
    v.position.y = y;
    v.color = c;
    v.tex_coord.x = v.tex_coord.y = 0;
    return v;
}

static SDL_Color clear_of(SDL_Color c)
{
    c.a = 0;
    return c;
}

static int dedupe(const float *xy, int n, int closed)
{
    int m = 0;
    n = MIN(n, VMAX / 2 - 8);
    for (int i = 0; i < n; i++) {
        float x = xy[i * 2], y = xy[i * 2 + 1];
        if (m && fabsf(x - pts[(m - 1) * 2]) < 0.01f && fabsf(y - pts[(m - 1) * 2 + 1]) < 0.01f)
            continue;
        pts[m * 2] = x;
        pts[m * 2 + 1] = y;
        m++;
    }
    if (closed && m > 1 && fabsf(pts[0] - pts[(m - 1) * 2]) < 0.01f && fabsf(pts[1] - pts[(m - 1) * 2 + 1]) < 0.01f)
        m--;
    return m;
}

static void edge_normal(int a, int b, float sign, float *nx, float *ny)
{
    float dx = pts[b * 2] - pts[a * 2], dy = pts[b * 2 + 1] - pts[a * 2 + 1];
    float len = sqrtf(dx * dx + dy * dy);
    if (len < 1e-4f) {
        *nx = *ny = 0;
        return;
    }
    *nx = dy / len * sign;
    *ny = -dx / len * sign;
}

static void miter(int i, int n, int closed, float sign, float *mx, float *my)
{
    float ax = 0, ay = 0, bx = 0, by = 0;
    int has_a = closed || i > 0, has_b = closed || i < n - 1;
    if (has_a)
        edge_normal((i + n - 1) % n, i, sign, &ax, &ay);
    if (has_b)
        edge_normal(i, (i + 1) % n, sign, &bx, &by);
    if (!has_a) {
        ax = bx;
        ay = by;
    }
    if (!has_b) {
        bx = ax;
        by = ay;
    }
    float x = ax + bx, y = ay + by;
    float len = sqrtf(x * x + y * y);
    if (len < 1e-4f) {
        *mx = ax;
        *my = ay;
        return;
    }
    x /= len;
    y /= len;
    float d = x * ax + y * ay;
    float k = d > 0.25f ? 1.0f / d : 4.0f;
    *mx = x * k;
    *my = y * k;
}

static float orientation(int n)
{
    float a = 0;
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        a += pts[i * 2] * pts[j * 2 + 1] - pts[j * 2] * pts[i * 2 + 1];
    }
    return a >= 0 ? 1.0f : -1.0f;
}

static void flush(SDL_Texture *tex, int nv, int ni)
{
    SDL_SetRenderDrawBlendMode(app.ren, SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(app.ren, tex, vb, nv, ib, ni);
}

static void convex(const float *xy, int count, SDL_Color c, SDL_Texture *tex, const SDL_FRect *uv)
{
    int n = dedupe(xy, count, 1);
    if (n < 3)
        return;
    float sign = orientation(n);
    for (int i = 0; i < n; i++) {
        float mx, my;
        miter(i, n, 1, sign, &mx, &my);
        float px = pts[i * 2], py = pts[i * 2 + 1];
        vb[i] = vtx(px - mx * AA * 0.5f, py - my * AA * 0.5f, c);
        vb[n + i] = vtx(px + mx * AA * 0.5f, py + my * AA * 0.5f, clear_of(c));
    }
    if (tex && uv) {
        for (int i = 0; i < 2 * n; i++) {
            vb[i].tex_coord.x = CLAMP((vb[i].position.x - uv->x) / uv->w, 0.0f, 1.0f);
            vb[i].tex_coord.y = CLAMP((vb[i].position.y - uv->y) / uv->h, 0.0f, 1.0f);
        }
    }
    int k = 0;
    for (int i = 1; i + 1 < n; i++) {
        ib[k++] = 0;
        ib[k++] = i;
        ib[k++] = i + 1;
    }
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        ib[k++] = i;
        ib[k++] = j;
        ib[k++] = n + j;
        ib[k++] = i;
        ib[k++] = n + j;
        ib[k++] = n + i;
    }
    flush(tex, 2 * n, k);
}

static void quad_idx(int *k, int a, int b, int c, int d)
{
    ib[(*k)++] = a;
    ib[(*k)++] = b;
    ib[(*k)++] = c;
    ib[(*k)++] = a;
    ib[(*k)++] = c;
    ib[(*k)++] = d;
}

static void stroke(const float *xy, int count, int closed, float t, SDL_Color c)
{
    int n = dedupe(xy, MIN(count, (VMAX - 8) / 4), closed);
    if (n < 2)
        return;
    if (t < 1.0f) {
        c.a = (Uint8)(c.a * fmaxf(t, 0.2f));
        t = 1.0f;
    }
    float hc = fmaxf(t * 0.5f - AA * 0.5f, 0.0f);
    float sign = closed ? orientation(n) : 1.0f;
    SDL_Color z = clear_of(c);
    for (int i = 0; i < n; i++) {
        float mx, my;
        miter(i, n, closed, sign, &mx, &my);
        float px = pts[i * 2], py = pts[i * 2 + 1];
        vb[i * 4] = vtx(px + mx * (hc + AA), py + my * (hc + AA), z);
        vb[i * 4 + 1] = vtx(px + mx * hc, py + my * hc, c);
        vb[i * 4 + 2] = vtx(px - mx * hc, py - my * hc, c);
        vb[i * 4 + 3] = vtx(px - mx * (hc + AA), py - my * (hc + AA), z);
    }
    int k = 0, nv = n * 4;
    int segs = closed ? n : n - 1;
    for (int i = 0; i < segs; i++) {
        int a = i * 4, b = ((i + 1) % n) * 4;
        quad_idx(&k, a, b, b + 1, a + 1);
        quad_idx(&k, a + 1, b + 1, b + 2, a + 2);
        quad_idx(&k, a + 2, b + 2, b + 3, a + 3);
    }
    if (!closed && !round_caps) {
        for (int e = 0; e < 2; e++) {
            int i = e ? n - 1 : 0, o = e ? n - 2 : 1;
            float dx = pts[i * 2] - pts[o * 2], dy = pts[i * 2 + 1] - pts[o * 2 + 1];
            float len = sqrtf(dx * dx + dy * dy);
            if (len < 1e-4f)
                continue;
            dx = dx / len * AA;
            dy = dy / len * AA;
            int base = i * 4;
            for (int q = 0; q < 4; q++)
                vb[nv + q] = vtx(vb[base + q].position.x + dx, vb[base + q].position.y + dy, z);
            quad_idx(&k, base, base + 1, nv + 1, nv);
            quad_idx(&k, base + 1, base + 2, nv + 2, nv + 1);
            quad_idx(&k, base + 2, base + 3, nv + 3, nv + 2);
            nv += 4;
        }
    }
    flush(NULL, nv, k);
    if (!closed && round_caps && t > 2.0f) {
        float e[4] = { pts[0], pts[1], pts[(n - 1) * 2], pts[(n - 1) * 2 + 1] };
        gfx_disc(e[0], e[1], t * 0.5f, c);
        gfx_disc(e[2], e[3], t * 0.5f, c);
    }
}

static void fan(const float *xy, int n, SDL_Color c)
{
    convex(xy, n, c, NULL, NULL);
}

void gfx_poly(const float *xy, int n, SDL_Color c)
{
    convex(xy, n, c, NULL, NULL);
}

void gfx_polyline(const float *xy, int n, float t, SDL_Color c)
{
    int saved = round_caps;
    round_caps = 1;
    stroke(xy, n, 0, t, c);
    round_caps = saved;
}

static int round_path(float x, float y, float w, float h, float r, float *xy)
{
    r = fmaxf(0.0f, fminf(r, fminf(w, h) / 2));
    int steps = CLAMP((int)(r / 1.5f), 3, 24);
    const float cxs[4] = { x + w - r, x + w - r, x + r, x + r };
    const float cys[4] = { y + r, y + h - r, y + h - r, y + r };
    const float a0[4] = { -90, 0, 90, 180 };
    int n = 0;
    for (int k = 0; k < 4; k++) {
        for (int i = 0; i <= steps; i++) {
            float a = (a0[k] + i * 90.0f / steps) * (float)M_PI / 180.0f;
            xy[n * 2] = cxs[k] + cosf(a) * r;
            xy[n * 2 + 1] = cys[k] + sinf(a) * r;
            n++;
        }
    }
    return n;
}

void gfx_round(int x, int y, int w, int h, int r, SDL_Color c)
{
    if (w <= 0 || h <= 0)
        return;
    if (r <= 0) {
        gfx_fill(x, y, w, h, c);
        return;
    }
    float xy[100 * 2];
    int n = round_path((float)x, (float)y, (float)w, (float)h, (float)r, xy);
    convex(xy, n, c, NULL, NULL);
}

void gfx_round_a(int x, int y, int w, int h, int r, SDL_Color c, Uint8 alpha)
{
    c.a = alpha;
    if (w <= 0 || h <= 0)
        return;
    float xy[100 * 2];
    int n = round_path((float)x, (float)y, (float)w, (float)h, (float)MAX(r, 0), xy);
    convex(xy, n, c, NULL, NULL);
}

void gfx_round_frame(int x, int y, int w, int h, int r, int t, SDL_Color c)
{
    float xy[100 * 2];
    float th = (float)MAX(t, 1);
    float in = th / 2;
    int n = round_path(x + in, y + in, w - 2 * in, h - 2 * in, fmaxf((float)r - in, 0.0f), xy);
    stroke(xy, n, 1, th, c);
}

void gfx_round_image(SDL_Texture *tex, int x, int y, int w, int h, int r)
{
    if (!tex || w <= 0 || h <= 0)
        return;
    float xy[100 * 2];
    int n = round_path((float)x, (float)y, (float)w, (float)h, (float)r, xy);
    SDL_FRect uv = { (float)x, (float)y, (float)w, (float)h };
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    convex(xy, n, (SDL_Color){ 255, 255, 255, 255 }, tex, &uv);
}

void gfx_line(float x0, float y0, float x1, float y1, float t, SDL_Color c)
{
    float xy[4] = { x0, y0, x1, y1 };
    stroke(xy, 2, 0, t, c);
}

static int circle_steps(float r)
{
    return CLAMP((int)(r * 1.4f) + 12, 16, 160);
}

void gfx_disc(float cx, float cy, float r, SDL_Color c)
{
    if (r <= 0)
        return;
    int n = circle_steps(r);
    float xy[160 * 2];
    for (int i = 0; i < n; i++) {
        float a = i * 2 * (float)M_PI / n;
        xy[i * 2] = cx + cosf(a) * r;
        xy[i * 2 + 1] = cy + sinf(a) * r;
    }
    convex(xy, n, c, NULL, NULL);
}

void gfx_ring(float cx, float cy, float r, float t, SDL_Color c)
{
    int n = circle_steps(r);
    float xy[160 * 2];
    for (int i = 0; i < n; i++) {
        float a = i * 2 * (float)M_PI / n;
        xy[i * 2] = cx + cosf(a) * r;
        xy[i * 2 + 1] = cy + sinf(a) * r;
    }
    stroke(xy, n, 1, t, c);
}

static SDL_Texture *shadow_texture(int r, int blur, int *size)
{
    ShadowTex *victim = &shadows[0];
    for (int i = 0; i < COUNTOF(shadows); i++) {
        ShadowTex *s = &shadows[i];
        if (s->tex && s->r == r && s->blur == blur) {
            s->stamp = ++shadow_tick;
            *size = s->size;
            return s->tex;
        }
        if (!s->tex || (victim->tex && s->stamp < victim->stamp))
            victim = s;
    }
    int ext = blur;
    int cs = ext + r;
    int n = cs * 2 + 2;
    SDL_Surface *surf = SDL_CreateRGBSurfaceWithFormat(0, n, n, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!surf)
        return NULL;
    float sigma = fmaxf(blur / 2.5f, 0.5f);
    float half = n / 2.0f - ext;
    for (int y = 0; y < n; y++) {
        Uint32 *row = (Uint32 *)((Uint8 *)surf->pixels + y * surf->pitch);
        for (int x = 0; x < n; x++) {
            float px = fabsf(x + 0.5f - n / 2.0f) - (half - r);
            float py = fabsf(y + 0.5f - n / 2.0f) - (half - r);
            float ox = fmaxf(px, 0), oy = fmaxf(py, 0);
            float d = sqrtf(ox * ox + oy * oy) + fminf(fmaxf(px, py), 0) - r;
            float a = 0.5f * erfcf(d / (sigma * 1.41421356f));
            row[x] = ((Uint32)(CLAMP(a, 0.0f, 1.0f) * 255.0f + 0.5f) << 24);
        }
    }
    SDL_Texture *tex = SDL_CreateTextureFromSurface(app.ren, surf);
    SDL_FreeSurface(surf);
    if (!tex)
        return NULL;
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    if (victim->tex)
        SDL_DestroyTexture(victim->tex);
    *victim = (ShadowTex){ r, blur, tex, n, ++shadow_tick };
    *size = n;
    return tex;
}

void gfx_soft_shadow(int x, int y, int w, int h, int r, int blur, int dy, Uint8 alpha)
{
    if (w <= 0 || h <= 0 || alpha == 0)
        return;
    r = CLAMP(r, 0, MIN(w, h) / 2);
    blur = MAX(blur, 1);
    int n;
    SDL_Texture *tex = shadow_texture(r, blur, &n);
    if (!tex)
        return;
    SDL_SetTextureAlphaMod(tex, alpha);
    int cs = blur + r;
    int X0 = x - blur, Y0 = y + dy - blur, X1 = x + w + blur, Y1 = y + dy + h + blur;
    int mw = X1 - X0 - 2 * cs, mh = Y1 - Y0 - 2 * cs;
    int sx[3] = { 0, cs, cs + 2 }, sw[3] = { cs, 2, cs };
    int dx[3] = { X0, X0 + cs, X1 - cs }, dw[3] = { cs, mw, cs };
    int dyy[3] = { Y0, Y0 + cs, Y1 - cs }, dh[3] = { cs, mh, cs };
    for (int j = 0; j < 3; j++)
        for (int i = 0; i < 3; i++) {
            if (dw[i] <= 0 || dh[j] <= 0)
                continue;
            SDL_Rect src = { sx[i], sx[j], sw[i], sw[j] };
            SDL_Rect dst = { dx[i], dyy[j], dw[i], dh[j] };
            SDL_RenderCopy(app.ren, tex, &src, &dst);
        }
}

static void star_points(float cx, float cy, float r, float *xy)
{
    for (int i = 0; i < 10; i++) {
        float rr = i % 2 ? r * 0.45f : r;
        float a = (float)(-M_PI / 2 + i * M_PI / 5);
        xy[i * 2] = cx + cosf(a) * rr;
        xy[i * 2 + 1] = cy + sinf(a) * rr;
    }
}

void gfx_icon(Icon icon, int cx, int cy, int size, SDL_Color c)
{
    round_caps = 1;
    float s = (float)size, x = (float)cx, y = (float)cy;
    float t = fmaxf(1.5f, s / 11);
    float h = s / 2;
    switch (icon) {
    case ICON_SEARCH:
        gfx_ring(x - s * 0.1f, y - s * 0.1f, s * 0.28f, t, c);
        gfx_line(x + s * 0.1f, y + s * 0.1f, x + h * 0.85f, y + h * 0.85f, t * 1.3f, c);
        break;
    case ICON_MENU:
        for (int i = -1; i <= 1; i++)
            gfx_line(x - h * 0.8f, y + i * s * 0.28f, x + h * 0.8f, y + i * s * 0.28f, t, c);
        break;
    case ICON_BACK:
        gfx_line(x - h * 0.7f, y, x + h * 0.8f, y, t, c);
        gfx_line(x - h * 0.7f, y, x - h * 0.1f, y - h * 0.6f, t, c);
        gfx_line(x - h * 0.7f, y, x - h * 0.1f, y + h * 0.6f, t, c);
        break;
    case ICON_BOOKMARK: {
        float xy[10] = { x - h * 0.6f, y - h, x + h * 0.6f, y - h, x + h * 0.6f, y + h, x, y + h * 0.45f,
                         x - h * 0.6f, y + h };
        fan(xy, 5, c);
        break;
    }
    case ICON_STAR: {
        float xy[20];
        star_points(x, y, h, xy);
        fan(xy, 10, c);
        break;
    }
    case ICON_STAR_EMPTY: {
        float xy[20];
        star_points(x, y, h, xy);
        for (int i = 0; i < 10; i++) {
            int j = (i + 1) % 10;
            gfx_line(xy[i * 2], xy[i * 2 + 1], xy[j * 2], xy[j * 2 + 1], t * 0.8f, c);
        }
        break;
    }
    case ICON_GRID:
        for (int i = 0; i < 4; i++) {
            float gx = x + (i % 2 ? h * 0.15f : -h * 0.85f), gy = y + (i / 2 ? h * 0.15f : -h * 0.85f);
            gfx_fill((int)gx, (int)gy, (int)(h * 0.7f), (int)(h * 0.7f), c);
        }
        break;
    case ICON_LIST:
        for (int i = -1; i <= 1; i++) {
            gfx_fill((int)(x - h * 0.85f), (int)(y + i * s * 0.3f - t / 2), (int)t + 1, (int)t + 1, c);
            gfx_line(x - h * 0.45f, y + i * s * 0.3f, x + h * 0.85f, y + i * s * 0.3f, t, c);
        }
        break;
    case ICON_CLOSE:
        gfx_line(x - h * 0.6f, y - h * 0.6f, x + h * 0.6f, y + h * 0.6f, t, c);
        gfx_line(x - h * 0.6f, y + h * 0.6f, x + h * 0.6f, y - h * 0.6f, t, c);
        break;
    case ICON_CHECK:
    {
        float xy[6] = { x - h * 0.7f, y, x - h * 0.15f, y + h * 0.55f, x + h * 0.75f, y - h * 0.6f };
        gfx_polyline(xy, 3, t * 1.2f, c);
    }
        break;
    case ICON_NOTE:
        gfx_frame((int)(x - h * 0.7f), (int)(y - h * 0.85f), (int)(h * 1.4f), (int)(h * 1.7f), (int)t, c);
        for (int i = 0; i < 3; i++)
            gfx_line(x - h * 0.4f, y - h * 0.4f + i * h * 0.4f, x + h * 0.4f, y - h * 0.4f + i * h * 0.4f, t * 0.8f, c);
        break;
    case ICON_CHEVRON_RIGHT:
    {
        float xy[6] = { x - h * 0.28f, y - h * 0.6f, x + h * 0.32f, y, x - h * 0.28f, y + h * 0.6f };
        gfx_polyline(xy, 3, t, c);
    }
        break;
    case ICON_CHEVRON_LEFT:
    {
        float xy[6] = { x + h * 0.28f, y - h * 0.6f, x - h * 0.32f, y, x + h * 0.28f, y + h * 0.6f };
        gfx_polyline(xy, 3, t, c);
    }
        break;
    case ICON_PAGES:
        gfx_frame((int)(x - h * 0.8f), (int)(y - h * 0.6f), (int)(h * 0.75f), (int)(h * 1.2f), (int)t, c);
        gfx_frame((int)(x + h * 0.05f), (int)(y - h * 0.6f), (int)(h * 0.75f), (int)(h * 1.2f), (int)t, c);
        break;
    case ICON_FILTER:
        for (int i = -1; i <= 1; i++) {
            float ly = y + i * h * 0.6f, kx = x + (i == 0 ? h * 0.35f : -h * 0.35f) * (i ? 1 : -1);
            gfx_line(x - h * 0.85f, ly, x + h * 0.85f, ly, t * 0.9f, c);
            gfx_disc(kx, ly, h * 0.2f, c);
        }
        break;
    case ICON_SORT:
        gfx_line(x - h * 0.4f, y - h * 0.85f, x - h * 0.4f, y + h * 0.85f, t * 0.9f, c);
        gfx_line(x - h * 0.4f, y - h * 0.85f, x - h * 0.8f, y - h * 0.4f, t * 0.9f, c);
        gfx_line(x + h * 0.4f, y + h * 0.85f, x + h * 0.4f, y - h * 0.85f, t * 0.9f, c);
        gfx_line(x + h * 0.4f, y + h * 0.85f, x + h * 0.8f, y + h * 0.4f, t * 0.9f, c);
        break;
    case ICON_KEBAB:
        for (int i = -1; i <= 1; i++)
            gfx_disc(x, y + i * h * 0.62f, fmaxf(1.6f, h * 0.15f), c);
        break;
    case ICON_CARET_RIGHT: {
        float xy[6] = { x - h * 0.3f, y - h * 0.45f, x + h * 0.35f, y, x - h * 0.3f, y + h * 0.45f };
        fan(xy, 3, c);
        break;
    }
    case ICON_CARET_DOWN: {
        float xy[6] = { x - h * 0.45f, y - h * 0.25f, x + h * 0.45f, y - h * 0.25f, x, y + h * 0.35f };
        fan(xy, 3, c);
        break;
    }
    case ICON_CHEVRON_DOWN:
    {
        float xy[6] = { x - h * 0.55f, y - h * 0.25f, x, y + h * 0.3f, x + h * 0.55f, y - h * 0.25f };
        gfx_polyline(xy, 3, t * 0.9f, c);
    }
        break;
    case ICON_CHEVRON_UP:
    {
        float xy[6] = { x - h * 0.55f, y + h * 0.25f, x, y - h * 0.3f, x + h * 0.55f, y + h * 0.25f };
        gfx_polyline(xy, 3, t * 0.9f, c);
    }
        break;
    case ICON_BOOK: {
        float l[8] = { x - h * 0.9f, y - h * 0.65f, x - h * 0.05f, y - h * 0.5f, x - h * 0.05f, y + h * 0.75f,
                       x - h * 0.9f, y + h * 0.6f };
        float r[8] = { x + h * 0.05f, y - h * 0.5f, x + h * 0.9f, y - h * 0.65f, x + h * 0.9f, y + h * 0.6f,
                       x + h * 0.05f, y + h * 0.75f };
        fan(l, 4, c);
        fan(r, 4, c);
        break;
    }
    case ICON_NOTEBOOK:
        gfx_frame((int)(x - h * 0.6f), (int)(y - h * 0.85f), (int)(h * 1.3f), (int)(h * 1.7f), (int)t, c);
        gfx_line(x - h * 0.25f, y - h * 0.85f, x - h * 0.25f, y + h * 0.85f, t * 0.8f, c);
        gfx_fill((int)(x - h * 0.85f), (int)(y - h * 0.5f), (int)(h * 0.35f), (int)t, c);
        gfx_fill((int)(x - h * 0.85f), (int)(y + h * 0.35f), (int)(h * 0.35f), (int)t, c);
        break;
    case ICON_FLAME: {
        float xy[22];
        for (int i = 0; i < 11; i++) {
            float a = (float)M_PI * 2 * i / 11 - (float)M_PI / 2;
            float rr = h * (i == 0 ? 1.0f : 0.62f);
            float px = cosf(a) * rr, py = sinf(a) * rr + h * 0.25f;
            if (i == 0)
                py = -h * 0.95f;
            if (i == 1 || i == 10)
                py -= h * 0.25f;
            xy[i * 2] = x + px;
            xy[i * 2 + 1] = y + py;
        }
        fan(xy, 11, c);
        break;
    }
    case ICON_BELL: {
        float xy[12] = { x - h * 0.55f, y + h * 0.45f, x - h * 0.5f, y - h * 0.2f, x - h * 0.2f, y - h * 0.7f,
                         x + h * 0.2f, y - h * 0.7f, x + h * 0.5f, y - h * 0.2f, x + h * 0.55f, y + h * 0.45f };
        fan(xy, 6, c);
        gfx_fill((int)(x - h * 0.8f), (int)(y + h * 0.4f), (int)(h * 1.6f), (int)(t * 1.2f), c);
        gfx_disc(x, y + h * 0.75f, h * 0.18f, c);
        break;
    }
    case ICON_TROPHY: {
        float xy[8] = { x - h * 0.6f, y - h * 0.8f, x + h * 0.6f, y - h * 0.8f, x + h * 0.3f, y + h * 0.1f,
                        x - h * 0.3f, y + h * 0.1f };
        fan(xy, 4, c);
        gfx_ring(x - h * 0.6f, y - h * 0.45f, h * 0.25f, t * 0.8f, c);
        gfx_ring(x + h * 0.6f, y - h * 0.45f, h * 0.25f, t * 0.8f, c);
        gfx_fill((int)(x - t / 2), (int)(y + h * 0.1f), (int)t + 1, (int)(h * 0.5f), c);
        gfx_fill((int)(x - h * 0.45f), (int)(y + h * 0.6f), (int)(h * 0.9f), (int)(t * 1.3f), c);
        break;
    }
    case ICON_COLLECTION:
        gfx_frame((int)(x - h * 0.85f), (int)(y - h * 0.4f), (int)(h * 1.7f), (int)(h * 1.2f), (int)t, c);
        gfx_line(x - h * 0.65f, y - h * 0.65f, x + h * 0.65f, y - h * 0.65f, t, c);
        gfx_line(x - h * 0.45f, y - h * 0.9f, x + h * 0.45f, y - h * 0.9f, t, c);
        break;
    case ICON_PLUS:
        gfx_line(x - h * 0.62f, y, x + h * 0.62f, y, t * 1.1f, c);
        gfx_line(x, y - h * 0.62f, x, y + h * 0.62f, t * 1.1f, c);
        break;
    case ICON_ELLIPSIS_CIRCLE:
        gfx_ring(x, y, h * 0.86f, fmaxf(1.4f, t * 0.85f), c);
        for (int i = -1; i <= 1; i++)
            gfx_disc(x + i * h * 0.4f, y, fmaxf(1.3f, h * 0.1f), c);
        break;
    case ICON_SUN:
        gfx_disc(x, y, h * 0.38f, c);
        for (int i = 0; i < 8; i++) {
            float a = i * (float)M_PI / 4;
            gfx_line(x + cosf(a) * h * 0.58f, y + sinf(a) * h * 0.58f, x + cosf(a) * h * 0.92f,
                     y + sinf(a) * h * 0.92f, t * 0.8f, c);
        }
        break;
    }
    round_caps = 0;
}

void gfx_arc(float cx, float cy, float r, float thick, float from, float to, SDL_Color c)
{
    if (to <= from)
        return;
    int segs = MAX(6, (int)(circle_steps(r) * (to - from)) + 1);
    float xy[170 * 2];
    segs = MIN(segs, 168);
    for (int i = 0; i <= segs; i++) {
        float a = ((from + (to - from) * i / segs) - 0.25f) * 2 * (float)M_PI;
        xy[i * 2] = cx + cosf(a) * r;
        xy[i * 2 + 1] = cy + sinf(a) * r;
    }
    if (to - from >= 0.999f) {
        stroke(xy, segs, 1, thick, c);
        return;
    }
    int saved = round_caps;
    round_caps = 1;
    stroke(xy, segs + 1, 0, thick, c);
    round_caps = saved;
}

void gfx_shadow(int x, int y, int w, int h, int spread)
{
    gfx_soft_shadow(x, y, w, h, S(12), spread * 3, spread, 46);
}

int gfx_font_h(TTF_Font *f)
{
    return TTF_FontHeight(f);
}

int gfx_text_w(TTF_Font *f, const char *s)
{
    int w = 0, h = 0;
    if (!s || !*s)
        return 0;
    TTF_SizeUTF8(f, s, &w, &h);
    return w;
}

static void ellipsize(TTF_Font *f, const char *s, int max_w, char *out, size_t n)
{
    snprintf(out, n, "%s", s);
    for (char *p = out; *p; p++)
        if (*p == '\n' || *p == '\t' || *p == '\r')
            *p = ' ';
    if (max_w <= 0 || gfx_text_w(f, out) <= max_w)
        return;
    static int bounds[4096];
    static char tmp[4096 + 8];
    int nb = 0;
    for (int i = 0; out[i] && nb < COUNTOF(bounds); i++)
        if (((unsigned char)out[i] & 0xC0) != 0x80)
            bounds[nb++] = i;
    int lo = 0, hi = nb - 1;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        memcpy(tmp, out, (size_t)bounds[mid]);
        memcpy(tmp + bounds[mid], "\xE2\x80\xA6", 4);
        if (gfx_text_w(f, tmp) <= max_w)
            lo = mid;
        else
            hi = mid - 1;
    }
    int cut = nb ? bounds[lo] : 0;
    while (cut > 0 && out[cut - 1] == ' ')
        cut--;
    if ((size_t)cut + 4 > n)
        cut = (int)n - 4;
    memcpy(out + cut, "\xE2\x80\xA6", 4);
}

static TextSlot *text_lookup(TTF_Font *f, const char *s, SDL_Color c, int max_w)
{
    uint64_t key = hash_str(s, 0);
    key = hash_bytes(&f, sizeof f, key);
    key = hash_bytes(&c, sizeof c, key);
    key = hash_bytes(&max_w, sizeof max_w, key);
    key |= 1;
    unsigned base = (unsigned)(key % TEXT_SLOTS);
    TextSlot *victim = NULL;
    for (int i = 0; i < TEXT_PROBE; i++) {
        TextSlot *t = &cache[(base + (unsigned)i) % TEXT_SLOTS];
        if (t->key == key && t->tex) {
            t->stamp = ++cache_tick;
            return t;
        }
        if (!victim || (victim->tex && (!t->tex || t->stamp < victim->stamp)))
            victim = t;
    }
    char buf[2048];
    ellipsize(f, s, max_w, buf, sizeof buf);
    SDL_Surface *surf = TTF_RenderUTF8_Blended(f, buf, c);
    if (!surf)
        return NULL;
    SDL_Texture *tex = SDL_CreateTextureFromSurface(app.ren, surf);
    int w = surf->w, h = surf->h;
    SDL_FreeSurface(surf);
    if (!tex)
        return NULL;
    if (victim->tex)
        SDL_DestroyTexture(victim->tex);
    victim->key = key;
    victim->tex = tex;
    victim->w = w;
    victim->h = h;
    victim->stamp = ++cache_tick;
    return victim;
}

void gfx_text_cache_clear(void)
{
    for (int i = 0; i < COUNTOF(shadows); i++) {
        if (shadows[i].tex)
            SDL_DestroyTexture(shadows[i].tex);
        memset(&shadows[i], 0, sizeof shadows[i]);
    }
    for (int i = 0; i < TEXT_SLOTS; i++) {
        if (cache[i].tex)
            SDL_DestroyTexture(cache[i].tex);
        memset(&cache[i], 0, sizeof cache[i]);
    }
}

int gfx_text(TTF_Font *f, const char *s, int x, int y, SDL_Color c, Align align, int max_w)
{
    if (!s || !*s)
        return 0;
    TextSlot *t = text_lookup(f, s, c, max_w);
    if (!t)
        return 0;
    if (align == ALIGN_CENTER)
        x -= t->w / 2;
    else if (align == ALIGN_RIGHT)
        x -= t->w;
    SDL_Rect d = { x, y, t->w, t->h };
    SDL_RenderCopy(app.ren, t->tex, NULL, &d);
    return t->w;
}

typedef struct {
    const char *s;
    int len;
    int marked;
    int newline;
} Token;

static int next_token(const char *text, int pos, const Flow *fl, Token *tk)
{
    const char *s = text + pos;
    if (!*s)
        return 0;
    tk->s = s;
    tk->newline = 0;
    int ms = fl->mark_len > 0 ? fl->mark_start : -1, me = ms + fl->mark_len;
    tk->marked = ms >= 0 && pos >= ms && pos < me;
    if (*s == '\n') {
        tk->len = 1;
        tk->newline = 1;
        return 1;
    }
    int i = 0;
    while (s[i] && s[i] != ' ' && s[i] != '\n') {
        int p = pos + i;
        if (ms >= 0 && i > 0 && (p == ms || p == me))
            break;
        i++;
    }
    while (s[i] == ' ') {
        int p = pos + i;
        if (ms >= 0 && i > 0 && (p == ms || p == me))
            break;
        i++;
    }
    tk->len = i;
    return 1;
}

int gfx_fit(TTF_Font *f, const char *s, int avail)
{
    int best = 0, i = 0;
    char tmp[1024];
    while (s[i]) {
        int j = i + 1;
        while (s[j] && ((unsigned char)s[j] & 0xC0) == 0x80)
            j++;
        memcpy(tmp, s, (size_t)j);
        tmp[j] = 0;
        if (gfx_text_w(f, tmp) > avail)
            break;
        best = i = j;
    }
    return best;
}

int gfx_flow(const Flow *fl, const char *text, int x, int y, int w, int draw)
{
    if (!text || !*text)
        return 0;
    int lh = gfx_font_h(fl->font) + fl->line_gap;
    int line = 0, cx = 0, pos = 0;
    int max_lines = fl->max_lines > 0 ? fl->max_lines : 1 << 20;
    char buf[1024];
    Token tk;
    while (next_token(text, pos, fl, &tk)) {
        pos += tk.len;
        if (tk.newline) {
            line++;
            cx = 0;
            if (line >= max_lines)
                break;
            continue;
        }
        int n = MIN(tk.len, (int)sizeof buf - 1);
        memcpy(buf, tk.s, (size_t)n);
        buf[n] = 0;
        TTF_Font *f = tk.marked && fl->mark_font ? fl->mark_font : fl->font;
        char trimmed[1024];
        snprintf(trimmed, sizeof trimmed, "%s", buf);
        size_t tl = strlen(trimmed);
        while (tl && trimmed[tl - 1] == ' ')
            trimmed[--tl] = 0;
        int tw = gfx_text_w(f, trimmed);
        int full = gfx_text_w(f, buf);
        if (cx > 0 && cx + tw > w) {
            line++;
            cx = 0;
            if (line >= max_lines) {
                if (draw)
                    gfx_text(fl->font, _("…"), x + w - gfx_text_w(fl->font, _("…")),
                             y + (line - 1) * lh, fl->color, ALIGN_LEFT, 0);
                break;
            }
        }
        SDL_Color c = tk.marked ? fl->mark_color : fl->color;
        char *rest = trimmed;
        while (tw > w - cx && line < max_lines - 1) {
            int cut = gfx_fit(f, rest, w - cx);
            if (cut <= 0)
                cut = 1;
            if (draw) {
                char piece[1024];
                snprintf(piece, sizeof piece, "%.*s", cut, rest);
                gfx_text(f, piece, x + cx, y + line * lh, c, ALIGN_LEFT, 0);
            }
            rest += cut;
            line++;
            cx = 0;
            tw = gfx_text_w(f, rest);
        }
        if (rest != trimmed) {
            memmove(trimmed, rest, strlen(rest) + 1);
            tl = strlen(trimmed);
            full = tw + (n && buf[n - 1] == ' ' ? gfx_text_w(f, " ") : 0);
        }
        if (draw && tl) {
            int last_line = line == max_lines - 1;
            gfx_text(f, trimmed, x + cx, y + line * lh, c, ALIGN_LEFT, last_line || tw > w ? w - cx : 0);
        }
        cx += full;
    }
    return (MIN(line, max_lines - 1) + 1) * lh;
}

int gfx_text_box(TTF_Font *f, const char *text, int x, int y, int w, int max_lines, SDL_Color c)
{
    Flow fl = { f, NULL, c, c, 0, 0, S(3), max_lines };
    return gfx_flow(&fl, text, x, y, w, 1);
}

SDL_Texture *gfx_texture(const Bitmap *bm)
{
    SDL_Texture *t = SDL_CreateTexture(app.ren, SDL_PIXELFORMAT_RGB24, SDL_TEXTUREACCESS_STATIC, bm->w, bm->h);
    if (!t)
        return NULL;
    SDL_UpdateTexture(t, NULL, bm->px, bm->stride);
    return t;
}

SDL_Color gfx_mix(SDL_Color a, SDL_Color b, float t)
{
    SDL_Color c = { (Uint8)(a.r + (b.r - a.r) * t), (Uint8)(a.g + (b.g - a.g) * t), (Uint8)(a.b + (b.b - a.b) * t),
                    255 };
    return c;
}

void gfx_toast(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(app.toast, sizeof app.toast, fmt, ap);
    va_end(ap);
    app.toast_until = SDL_GetTicks() + 2200;
    app.dirty = 1;
}

void gfx_draw_toast(void)
{
    if (!app.toast_until)
        return;
    const Theme *t = theme();
    int dark = t->paper.r + t->paper.g + t->paper.b < 200;
    int tw = MIN(gfx_text_w(app.f_bold, app.toast), app.w - S(80));
    int fh = gfx_font_h(app.f_bold);
    int pw = tw + S(48), ph = fh + S(26);
    int x = (app.w - pw) / 2, y = app.h - S(110) - ph;
    gfx_soft_shadow(x, y, pw, ph, ph / 2, S(22), S(8), 60);
    SDL_Color bg = dark ? (SDL_Color){ 58, 58, 62, 255 } : (SDL_Color){ 255, 255, 255, 255 };
    gfx_round_a(x, y, pw, ph, ph / 2, bg, 246);
    gfx_round_frame(x, y, pw, ph, ph / 2, 1, dark ? (SDL_Color){ 80, 80, 86, 255 } : (SDL_Color){ 226, 226, 230, 255 });
    gfx_text(app.f_bold, app.toast, app.w / 2, y + (ph - fh) / 2, dark ? (SDL_Color){ 255, 255, 255, 255 } : (SDL_Color){ 28, 28, 30, 255 },
             ALIGN_CENTER, app.w - S(80));
}

int gfx_is_dark(void)
{
    const Theme *t = theme();
    return t->paper.r + t->paper.g + t->paper.b < 200;
}

void gfx_close_button(int cx, int cy, int hover)
{
    const Theme *t = theme();
    float r = (float)S(15);
    gfx_disc((float)cx, (float)cy, r, hover ? gfx_mix(t->pill, t->dim, 0.25f) : t->pill);
    gfx_icon(ICON_CLOSE, cx, cy, S(13), gfx_mix(t->dim, t->text, 0.25f));
}

void gfx_switch(int x, int y, int on, float knob)
{
    const Theme *t = theme();
    int w = S(51), h = S(31);
    SDL_Color green = gfx_is_dark() ? (SDL_Color){ 48, 209, 88, 255 } : (SDL_Color){ 52, 199, 89, 255 };
    SDL_Color off = gfx_is_dark() ? (SDL_Color){ 57, 57, 61, 255 } : (SDL_Color){ 233, 233, 235, 255 };
    gfx_round(x, y, w, h, h / 2, gfx_mix(off, green, on ? 1.0f : 0.0f));
    (void)t;
    float k = on ? 1.0f : 0.0f;
    if (knob >= 0)
        k = knob;
    int d = h - S(4);
    int kx = x + S(2) + (int)((w - d - S(4)) * k);
    gfx_soft_shadow(kx, y + S(2), d, d, d / 2, S(6), S(2), 50);
    gfx_disc(kx + d / 2.0f, y + S(2) + d / 2.0f, d / 2.0f, (SDL_Color){ 255, 255, 255, 255 });
}

void gfx_cycle_theme(void)
{
    db.set.theme = (db.set.theme + 1) % THEME_COUNT;
    store_touch();
    gfx_toast(_("Theme: %s"), _(theme()->name));
}

void gfx_screen_filter(void)
{
    int b = CLAMP(db.set.brightness, 1, 10), w = CLAMP(db.set.warmth, 0, 10);
    if (b >= 10 && w == 0)
        return;
    float k = 0.5f + 0.05f * b;
    int r = (int)(255 * k), g = (int)((255 - w * 7) * k), bl = (int)((255 - w * 17) * k);
    SDL_SetRenderDrawBlendMode(app.ren, SDL_BLENDMODE_MOD);
    SDL_SetRenderDrawColor(app.ren, (Uint8)r, (Uint8)g, (Uint8)bl, 255);
    SDL_Rect all = { 0, 0, app.w, app.h };
    SDL_RenderFillRect(app.ren, &all);
}

int gfx_mouse(const SDL_Event *e, int *x, int *y)
{
    switch (e->type) {
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
        *x = (int)(e->button.x * app.ms);
        *y = (int)(e->button.y * app.ms);
        return 1;
    case SDL_MOUSEMOTION:
        *x = (int)(e->motion.x * app.ms);
        *y = (int)(e->motion.y * app.ms);
        return 1;
    default: {
        int mx, my;
        SDL_GetMouseState(&mx, &my);
        *x = (int)(mx * app.ms);
        *y = (int)(my * app.ms);
        return 0;
    }
    }
}

int gfx_hit(const SDL_Rect *r, int x, int y)
{
    return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h;
}
