#include "sheet.h"

#include <stdlib.h>

#define MAX_SHEETS 16

static Sheet *stack[MAX_SHEETS];
static int depth;
static int swallow_up;

static void gc(void)
{
    int w = 0;
    for (int i = 0; i < depth; i++) {
        Sheet *s = stack[i];
        if (s->dead) {
            if (s->cls->destroy)
                s->cls->destroy(s);
            free(s);
        } else {
            stack[w++] = s;
        }
    }
    if (w != depth)
        app.dirty = 1;
    depth = w;
}

void sheet_push(Sheet *s)
{
    gc();
    if (depth == MAX_SHEETS) {
        if (s->cls->destroy)
            s->cls->destroy(s);
        free(s);
        return;
    }
    stack[depth++] = s;
    if (s->cls->layout)
        s->cls->layout(s);
    app.dirty = 1;
}

void sheet_close(Sheet *s)
{
    if (s)
        s->dead = 1;
    app.dirty = 1;
}

void sheet_close_all(void)
{
    for (int i = 0; i < depth; i++)
        stack[i]->dead = 1;
    gc();
}

int sheet_count(void)
{
    int n = 0;
    for (int i = 0; i < depth; i++)
        n += !stack[i]->dead;
    return n;
}

Sheet *sheet_top(void)
{
    for (int i = depth - 1; i >= 0; i--)
        if (!stack[i]->dead)
            return stack[i];
    return NULL;
}

int sheet_event(const SDL_Event *e)
{
    gc();
    if (e->type == SDL_MOUSEBUTTONUP && swallow_up) {
        swallow_up = 0;
        return 1;
    }
    Sheet *s = sheet_top();
    if (!s)
        return 0;
    if (e->type == SDL_MOUSEBUTTONDOWN && (s->flags & SHEET_DISMISS_OUTSIDE)) {
        int x, y;
        gfx_mouse(e, &x, &y);
        if (!gfx_hit(&s->r, x, y)) {
            sheet_close(s);
            swallow_up = 1;
            gc();
            return 1;
        }
    }
    int flags = s->flags;
    int used = s->cls->event ? s->cls->event(s, e) : 0;
    if (!used && e->type == SDL_KEYDOWN && e->key.keysym.sym == SDLK_ESCAPE) {
        sheet_close(s);
        used = 1;
    }
    gc();
    if (!used && (flags & SHEET_PASSTHROUGH))
        return 0;
    return 1;
}

void sheet_draw(void)
{
    gc();
    int top_dim = -1;
    for (int i = depth - 1; i >= 0; i--)
        if (stack[i]->flags & SHEET_DIM) {
            top_dim = i;
            break;
        }
    for (int i = 0; i < depth; i++) {
        if (i == top_dim)
            gfx_fill_a(0, 0, app.w, app.h, (SDL_Color){ 0, 0, 0, 255 }, gfx_is_dark() ? 120 : 72);
        if (stack[i]->cls->draw)
            stack[i]->cls->draw(stack[i]);
    }
}

int sheet_idle(void)
{
    int busy = 0;
    for (int i = 0; i < depth; i++)
        if (!stack[i]->dead && stack[i]->cls->idle)
            busy |= stack[i]->cls->idle(stack[i]);
    return busy;
}

void sheet_relayout(void)
{
    for (int i = 0; i < depth; i++)
        if (stack[i]->cls->layout)
            stack[i]->cls->layout(stack[i]);
}

int panel_header_h(void)
{
    return S(70);
}

SDL_Rect panel_rect(int max_w, int h)
{
    SDL_Rect r;
    r.w = MIN(app.w - S(28), S((float)max_w));
    r.h = MIN(h, app.h - S(40));
    r.x = (app.w - r.w) / 2;
    r.y = (app.h - r.h) / 2;
    return r;
}

int panel_close_hit(const Sheet *s, int x, int y);

SDL_Rect panel_draw(Sheet *s, const char *title, const char *subtitle)
{
    const Theme *t = theme();
    SDL_Rect r = s->r;
    int rad = S(14);
    gfx_soft_shadow(r.x, r.y, r.w, r.h, rad, S(40), S(14), gfx_is_dark() ? 140 : 70);
    gfx_round(r.x, r.y, r.w, r.h, rad, t->paper);
    if (gfx_is_dark())
        gfx_round_frame(r.x, r.y, r.w, r.h, rad, 1, t->line);
    int hh = panel_header_h();
    int th = gfx_font_h(app.f_bold);
    int sh = gfx_font_h(app.f_small);
    int cx = r.x + r.w / 2, tw = r.w - S(140);
    if (subtitle && *subtitle) {
        int y0 = r.y + (hh - th - sh - S(2)) / 2;
        gfx_text(app.f_bold, title, cx, y0, t->text, ALIGN_CENTER, tw);
        gfx_text(app.f_small, subtitle, cx, y0 + th + S(2), t->dim, ALIGN_CENTER, tw);
    } else {
        gfx_text(app.f_bold, title, cx, r.y + (hh - th) / 2, t->text, ALIGN_CENTER, tw);
    }
    int mx, my;
    gfx_mouse(&(SDL_Event){ 0 }, &mx, &my);
    gfx_close_button(r.x + r.w - S(32), r.y + hh / 2, panel_close_hit(s, mx, my));
    gfx_fill(r.x, r.y + hh - 1, r.w, 1, gfx_mix(t->paper, t->line, 0.8f));
    SDL_Rect c = { r.x, r.y + hh, r.w, r.h - hh };
    return c;
}

int panel_close_hit(const Sheet *s, int x, int y)
{
    SDL_Rect c = { s->r.x + s->r.w - S(60), s->r.y, S(60), panel_header_h() };
    return gfx_hit(&c, x, y);
}
