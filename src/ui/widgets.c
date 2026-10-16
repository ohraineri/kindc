#include "widgets.h"

#include <stdio.h>
#include <stdlib.h>

static int row_height(int lines)
{
    return gfx_font_h(app.f_normal) + (lines - 1) * (gfx_font_h(app.f_small) + S(3)) + S(20);
}

static int list_count(ListSheet *l)
{
    return l->ops->count ? l->ops->count(l) : 0;
}

static int list_footer_h(const ListSheet *l)
{
    return l->footer[0] ? S(40) : S(8);
}

static void list_layout(Sheet *s)
{
    ListSheet *l = (ListSheet *)s;
    if (l->max_w > 0) {
        int n = list_count(l);
        int want = panel_header_h() + MAX(n, 3) * row_height(l->lines) + list_footer_h(l) + S(12);
        s->r = panel_rect(l->max_w, want);
    } else {
        s->r = panel_rect(720, app.h);
    }
}

int list_visible(const ListSheet *l)
{
    int avail = l->base.r.h - panel_header_h() - list_footer_h(l) - S(8);
    return MAX(1, avail / row_height(l->lines));
}

void list_clamp(ListSheet *l)
{
    int n = list_count(l), vis = list_visible(l);
    if (l->sel >= n)
        l->sel = n - 1;
    if (l->sel < 0)
        l->sel = 0;
    if (l->top > n - vis)
        l->top = n - vis;
    if (l->top < 0)
        l->top = 0;
}

void list_select(ListSheet *l, int i)
{
    l->sel = i;
    int vis = list_visible(l);
    if (l->sel < l->top)
        l->top = l->sel;
    if (l->sel >= l->top + vis)
        l->top = l->sel - vis + 1;
    list_clamp(l);
    app.dirty = 1;
}

void list_center(ListSheet *l, int i)
{
    l->sel = i;
    l->top = i - list_visible(l) / 2;
    list_clamp(l);
    app.dirty = 1;
}

static void list_draw(Sheet *s)
{
    ListSheet *l = (ListSheet *)s;
    const Theme *t = theme();
    list_layout(s);
    list_clamp(l);
    SDL_Rect c = panel_draw(s, l->title, l->subtitle);
    int n = list_count(l), vis = list_visible(l), rh = row_height(l->lines);
    int fn = gfx_font_h(app.f_normal), fs = gfx_font_h(app.f_small);
    SDL_Rect clip = { c.x, c.y, c.w, c.h - list_footer_h(l) };
    SDL_RenderSetClipRect(app.ren, &clip);
    for (int r = 0; r <= vis && l->top + r < n; r++) {
        int i = l->top + r;
        ListRow row;
        memset(&row, 0, sizeof row);
        row.swatch = -1;
        l->ops->row(l, i, &row);
        int y = c.y + S(4) + r * rh;
        int x = c.x + S(24) + row.indent * S(18);
        int right = c.x + c.w - S(26);
        if (i == l->sel)
            gfx_round(c.x + S(10), y + S(2), c.w - S(20), rh - S(4), S(10), t->pill);
        if (row.accent)
            gfx_fill(c.x + S(12), y + S(10), S(4), rh - S(20), t->accent);
        if (row.swatch >= 0 && row.swatch < HL_COLORS) {
            gfx_disc((float)(x + S(7)), (float)(y + rh / 2), (float)S(7), HL_RGB[row.swatch]);
            x += S(24);
        }
        if (row.icon > 0) {
            gfx_icon((Icon)(row.icon - 1), x + S(9), y + S(10) + fn / 2, S(16), row.accent ? t->accent : t->dim);
            x += S(28);
        }
        int rw = row.right[0] ? gfx_text(app.f_small, row.right, right, y + S(10) + (fn - fs) / 2, t->dim, ALIGN_RIGHT, c.w / 3) : 0;
        SDL_Color tc = row.dim ? t->dim : row.accent ? t->accent : t->text;
        gfx_text(app.f_normal, row.title, x, y + S(10), tc, ALIGN_LEFT, right - x - rw - S(12));
        if (l->lines > 1 && row.sub[0]) {
            Flow fl = { app.f_small, app.f_small_bold, t->dim, t->text, row.mark_start, row.mark_len, S(3), l->lines - 1 };
            gfx_flow(&fl, row.sub, x, y + S(12) + fn, right - x, 1);
        }
        if (i != l->sel && r < vis - 1 && i < n - 1)
            gfx_fill(x, y + rh - 1, c.x + c.w - x, 1, gfx_mix(t->paper, t->line, 0.7f));
    }
    SDL_RenderSetClipRect(app.ren, NULL);
    if (n == 0 && l->empty[0])
        gfx_text_box(app.f_normal, l->empty, c.x + S(32), c.y + S(28), c.w - S(64), 4, t->dim);
    if (n > vis) {
        int ty = c.y + S(4), th = vis * rh;
        int kh = MAX(S(24), th * vis / n);
        int ky = ty + (th - kh) * l->top / MAX(1, n - vis);
        gfx_round(c.x + c.w - S(9), ky, S(4), kh, S(2), t->line);
    }
    if (l->footer[0])
        gfx_text(app.f_small, l->footer, c.x + c.w / 2, c.y + c.h - S(30), t->dim, ALIGN_CENTER, c.w - S(40));
}

static int list_row_at(ListSheet *l, int x, int y)
{
    SDL_Rect c = { l->base.r.x, l->base.r.y + panel_header_h() + S(4), l->base.r.w,
                   l->base.r.h - panel_header_h() - list_footer_h(l) - S(4) };
    if (!gfx_hit(&c, x, y))
        return -1;
    int i = l->top + (y - c.y) / row_height(l->lines);
    return i < list_count(l) ? i : -1;
}

static int list_event(Sheet *s, const SDL_Event *e)
{
    ListSheet *l = (ListSheet *)s;
    int n = list_count(l), vis = list_visible(l);
    int x, y;
    switch (e->type) {
    case SDL_KEYDOWN: {
        SDL_Keycode k = e->key.keysym.sym;
        if (l->ops->key && l->ops->key(l, l->sel, k, e->key.keysym.mod))
            return 1;
        switch (k) {
        case SDLK_UP: list_select(l, l->sel - 1); return 1;
        case SDLK_DOWN: list_select(l, l->sel + 1); return 1;
        case SDLK_PAGEUP: list_select(l, l->sel - vis); return 1;
        case SDLK_PAGEDOWN: list_select(l, l->sel + vis); return 1;
        case SDLK_HOME: list_select(l, 0); return 1;
        case SDLK_END: list_select(l, n - 1); return 1;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
            if (n > 0 && l->ops->activate)
                l->ops->activate(l, l->sel);
            return 1;
        case SDLK_PERIOD:
        case SDLK_MENU:
        case SDLK_APPLICATION:
            if (n > 0 && l->ops->context) {
                int ry = l->base.r.y + panel_header_h() + (l->sel - l->top) * row_height(l->lines);
                l->ops->context(l, l->sel, l->base.r.x + l->base.r.w / 2, ry + row_height(l->lines));
            }
            return 1;
        }
        return 0;
    }
    case SDL_MOUSEWHEEL:
        l->top -= e->wheel.y * 3;
        list_clamp(l);
        app.dirty = 1;
        return 1;
    case SDL_MOUSEBUTTONUP: {
        gfx_mouse(e, &x, &y);
        if (panel_close_hit(s, x, y)) {
            sheet_close(s);
            return 1;
        }
        int i = list_row_at(l, x, y);
        if (i < 0)
            return 1;
        l->sel = i;
        app.dirty = 1;
        if (e->button.button == SDL_BUTTON_RIGHT && l->ops->context)
            l->ops->context(l, i, x, y);
        else if (e->button.button == SDL_BUTTON_LEFT && l->ops->activate)
            l->ops->activate(l, i);
        return 1;
    }
    }
    return 1;
}

static int list_idle(Sheet *s)
{
    ListSheet *l = (ListSheet *)s;
    return l->ops->idle ? l->ops->idle(l) : 0;
}

static void list_destroy(Sheet *s)
{
    ListSheet *l = (ListSheet *)s;
    if (l->ops->destroy)
        l->ops->destroy(l);
}

static const SheetClass LIST_CLASS = { list_layout, list_draw, list_event, list_idle, list_destroy };

ListSheet *list_open(const char *title, const ListOps *ops, void *ctx, int lines)
{
    ListSheet *l = xcalloc(1, sizeof *l);
    l->base.cls = &LIST_CLASS;
    l->base.flags = SHEET_DIM | SHEET_DISMISS_OUTSIDE;
    l->ops = ops;
    l->ctx = ctx;
    l->lines = MAX(1, lines);
    snprintf(l->title, sizeof l->title, "%s", title);
    sheet_push(&l->base);
    return l;
}

typedef struct {
    int id;
    char label[200];
    char hint[64];
    int checked;
    int swatch;
    int disabled;
    int separator;
} MenuItem;

struct MenuSheet {
    Sheet base;
    char title[200];
    MenuFn fn;
    void *ctx;
    VEC(MenuItem) items;
    int sel;
    int anchored;
    int ax, ay;
    int toolbar;
    int sep_next;
    SDL_Rect around;
};

static int menu_item_h(void)
{
    return gfx_font_h(app.f_normal) + S(22);
}

static int menu_title_h(const MenuSheet *m)
{
    return m->title[0] ? gfx_font_h(app.f_small) + S(24) : S(6);
}

static int toolbar_item_w(const MenuItem *it)
{
    return it->swatch >= 0 ? S(40) : gfx_text_w(app.f_normal, it->label) + S(30);
}

static void menu_layout(Sheet *s)
{
    MenuSheet *m = (MenuSheet *)s;
    if (m->toolbar) {
        int w = S(12);
        for (int i = 0; i < m->items.n; i++)
            w += toolbar_item_w(&m->items.v[i]);
        int h = menu_item_h() + S(8);
        w = MIN(w, app.w - S(16));
        int x = m->around.x + m->around.w / 2 - w / 2;
        int y = m->around.y - h - S(12);
        if (y < S(8))
            y = m->around.y + m->around.h + S(12);
        if (y + h > app.h - S(8))
            y = app.h / 2 - h / 2;
        s->r = (SDL_Rect){ CLAMP(x, S(8), app.w - w - S(8)), y, w, h };
        return;
    }
    int w = gfx_text_w(app.f_bold, m->title) + S(48);
    for (int i = 0; i < m->items.n; i++) {
        MenuItem *it = &m->items.v[i];
        int iw = gfx_text_w(app.f_normal, it->label) + S(80) + (it->hint[0] ? gfx_text_w(app.f_small, it->hint) + S(24) : 0);
        w = MAX(w, iw);
    }
    w = CLAMP(w, S(240), app.w - S(32));
    int seps = 0;
    for (int i = 0; i < m->items.n; i++)
        seps += m->items.v[i].separator;
    int h = menu_title_h(m) + m->items.n * menu_item_h() + seps * S(9) + S(8);
    h = MIN(h, app.h - S(32));
    int x = m->anchored ? m->ax : (app.w - w) / 2;
    int y = m->anchored ? m->ay : (app.h - h) / 2;
    s->r = (SDL_Rect){ CLAMP(x, S(16), MAX(S(16), app.w - w - S(16))), CLAMP(y, S(16), MAX(S(16), app.h - h - S(16))), w, h };
}

static SDL_Rect menu_item_rect(MenuSheet *m, int i)
{
    SDL_Rect r = m->base.r;
    if (m->toolbar) {
        int x = r.x + S(6);
        for (int k = 0; k < i; k++)
            x += toolbar_item_w(&m->items.v[k]);
        return (SDL_Rect){ x, r.y + S(4), toolbar_item_w(&m->items.v[i]), r.h - S(8) };
    }
    int y = r.y + menu_title_h(m);
    for (int k = 0; k <= i; k++)
        if (m->items.v[k].separator)
            y += S(9);
    return (SDL_Rect){ r.x + S(6), y + i * menu_item_h(), r.w - S(12), menu_item_h() };
}

static void menu_draw(Sheet *s)
{
    MenuSheet *m = (MenuSheet *)s;
    const Theme *t = theme();
    menu_layout(s);
    SDL_Rect r = s->r;
    int rad = S(14);
    gfx_soft_shadow(r.x, r.y, r.w, r.h, rad, S(36), S(12), gfx_is_dark() ? 150 : 64);
    if (m->toolbar) {
        gfx_round(r.x, r.y, r.w, r.h, rad, gfx_is_dark() ? (SDL_Color){ 58, 58, 62, 255 } : (SDL_Color){ 38, 38, 40, 255 });
    } else {
        gfx_round_a(r.x, r.y, r.w, r.h, rad, gfx_is_dark() ? (SDL_Color){ 37, 37, 40, 255 } : t->paper, 250);
        gfx_round_frame(r.x, r.y, r.w, r.h, rad, 1, gfx_is_dark() ? t->line : gfx_mix(t->paper, t->line, 0.55f));
        if (m->title[0]) {
            gfx_text(app.f_small, m->title, r.x + r.w / 2, r.y + S(12), t->dim, ALIGN_CENTER, r.w - S(44));
            gfx_fill(r.x, r.y + menu_title_h(m) - S(4), r.w, 1, gfx_mix(t->paper, t->line, 0.8f));
        }
    }
    int fh = gfx_font_h(app.f_normal);
    for (int i = 0; i < m->items.n; i++) {
        MenuItem *it = &m->items.v[i];
        SDL_Rect ir = menu_item_rect(m, i);
        if (ir.y + ir.h > r.y + r.h)
            break;
        if (it->separator && !m->toolbar)
            gfx_fill(r.x, ir.y - S(5), r.w, S(6), gfx_is_dark() ? (SDL_Color){ 28, 28, 30, 255 } : gfx_mix(t->canvas, t->line, 0.25f));
        if (m->toolbar) {
            SDL_Color fg = (SDL_Color){ 255, 255, 255, 255 };
            if (i == m->sel)
                gfx_round(ir.x, ir.y, ir.w, ir.h, S(10), (SDL_Color){ 80, 80, 86, 255 });
            if (it->swatch >= 0) {
                gfx_disc((float)(ir.x + ir.w / 2), (float)(ir.y + ir.h / 2), (float)S(11), HL_RGB[it->swatch]);
                if (it->checked > 0)
                    gfx_ring((float)(ir.x + ir.w / 2), (float)(ir.y + ir.h / 2), (float)S(14), (float)S(2), fg);
            } else {
                gfx_text(app.f_normal, it->label, ir.x + ir.w / 2, ir.y + (ir.h - fh) / 2, fg, ALIGN_CENTER, 0);
            }
            continue;
        }
        if (i == m->sel && !it->disabled)
            gfx_round(ir.x, ir.y, ir.w, ir.h, S(9), t->pill);
        int x = ir.x + S(16);
        if (it->checked > 0)
            gfx_icon(ICON_CHECK, x + S(8), ir.y + ir.h / 2, S(16), t->accent);
        if (it->swatch >= 0)
            gfx_disc((float)(x + S(8)), (float)(ir.y + ir.h / 2), (float)S(8), HL_RGB[it->swatch]);
        if (it->checked >= 0 || it->swatch >= 0)
            x += S(30);
        gfx_text(app.f_normal, it->label, x, ir.y + (ir.h - fh) / 2, it->disabled ? t->dim : t->text, ALIGN_LEFT,
                 ir.x + ir.w - x - S(16));
        if (it->hint[0])
            gfx_text(app.f_small, it->hint, ir.x + ir.w - S(16), ir.y + (ir.h - gfx_font_h(app.f_small)) / 2, t->dim,
                     ALIGN_RIGHT, 0);
    }
}

static void menu_activate(MenuSheet *m, int i)
{
    if (i < 0 || i >= m->items.n || m->items.v[i].disabled)
        return;
    int id = m->items.v[i].id;
    MenuFn fn = m->fn;
    void *ctx = m->ctx;
    sheet_close(&m->base);
    if (fn)
        fn(ctx, id);
}

static void menu_move(MenuSheet *m, int d)
{
    int n = m->items.n;
    for (int k = 0; k < n; k++) {
        m->sel = (m->sel + d + n) % n;
        if (!m->items.v[m->sel].disabled)
            break;
    }
    app.dirty = 1;
}

static int menu_event(Sheet *s, const SDL_Event *e)
{
    MenuSheet *m = (MenuSheet *)s;
    int x, y;
    switch (e->type) {
    case SDL_KEYDOWN:
        switch (e->key.keysym.sym) {
        case SDLK_UP:
        case SDLK_LEFT:
            menu_move(m, -1);
            return 1;
        case SDLK_DOWN:
        case SDLK_RIGHT:
        case SDLK_TAB:
            menu_move(m, 1);
            return 1;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
        case SDLK_SPACE:
            menu_activate(m, m->sel);
            return 1;
        }
        return e->key.keysym.sym != SDLK_ESCAPE;
    case SDL_MOUSEMOTION:
        gfx_mouse(e, &x, &y);
        for (int i = 0; i < m->items.n; i++) {
            SDL_Rect ir = menu_item_rect(m, i);
            if (gfx_hit(&ir, x, y) && m->sel != i && !m->items.v[i].disabled) {
                m->sel = i;
                app.dirty = 1;
            }
        }
        return 1;
    case SDL_MOUSEBUTTONUP:
        gfx_mouse(e, &x, &y);
        for (int i = 0; i < m->items.n; i++) {
            SDL_Rect ir = menu_item_rect(m, i);
            if (gfx_hit(&ir, x, y)) {
                menu_activate(m, i);
                break;
            }
        }
        return 1;
    }
    return 1;
}

static void menu_destroy(Sheet *s)
{
    MenuSheet *m = (MenuSheet *)s;
    vec_free(&m->items);
}

static const SheetClass MENU_CLASS = { menu_layout, menu_draw, menu_event, NULL, menu_destroy };

MenuSheet *menu_new(const char *title, MenuFn fn, void *ctx)
{
    MenuSheet *m = xcalloc(1, sizeof *m);
    m->base.cls = &MENU_CLASS;
    m->base.flags = SHEET_DIM | SHEET_DISMISS_OUTSIDE;
    snprintf(m->title, sizeof m->title, "%s", title ? title : "");
    m->fn = fn;
    m->ctx = ctx;
    return m;
}

static MenuItem *menu_push(MenuSheet *m, int id, const char *label)
{
    MenuItem it;
    memset(&it, 0, sizeof it);
    it.id = id;
    it.checked = -1;
    it.swatch = -1;
    it.separator = m->sep_next;
    m->sep_next = 0;
    snprintf(it.label, sizeof it.label, "%s", label ? label : "");
    vec_push(&m->items, it);
    return &m->items.v[m->items.n - 1];
}

void menu_add(MenuSheet *m, int id, const char *label, const char *hint)
{
    MenuItem *it = menu_push(m, id, label);
    if (hint)
        snprintf(it->hint, sizeof it->hint, "%s", hint);
}

void menu_add_check(MenuSheet *m, int id, const char *label, int checked)
{
    menu_push(m, id, label)->checked = !!checked;
}

void menu_add_swatch(MenuSheet *m, int id, int color, int checked)
{
    MenuItem *it = menu_push(m, id, _(HL_NAMES[color]));
    it->swatch = color;
    it->checked = checked ? 1 : -1;
}

void menu_add_separator(MenuSheet *m)
{
    m->sep_next = m->items.n > 0;
}

void menu_disable_last(MenuSheet *m)
{
    if (m->items.n)
        m->items.v[m->items.n - 1].disabled = 1;
}

void menu_anchor(MenuSheet *m, int x, int y)
{
    m->anchored = 1;
    m->ax = x;
    m->ay = y;
    m->base.flags &= ~SHEET_DIM;
}

void menu_toolbar(MenuSheet *m, SDL_Rect around)
{
    m->toolbar = 1;
    m->around = around;
    m->base.flags &= ~SHEET_DIM;
}

void menu_show(MenuSheet *m)
{
    m->sel = 0;
    while (m->sel < m->items.n && m->items.v[m->sel].disabled)
        m->sel++;
    if (m->toolbar)
        m->sel = -1;
    sheet_push(&m->base);
}

typedef struct {
    Sheet base;
    char title[200];
    char hint[300];
    char text[4096];
    int cursor;
    int flags;
    InputFn fn;
    void *ctx;
} InputSheet;

static int input_box_h(const InputSheet *in)
{
    return in->flags & INPUT_MULTILINE ? S(170) : gfx_font_h(app.f_large) + S(18);
}

static void input_layout(Sheet *s)
{
    InputSheet *in = (InputSheet *)s;
    s->r = panel_rect(600, panel_header_h() + S(40) + input_box_h(in) + S(84));
    s->r.y = MIN(s->r.y, app.h / 4);
}

static SDL_Rect input_button(const InputSheet *in, int which)
{
    SDL_Rect r = in->base.r;
    int bw = S(130), bh = S(40);
    int x = which ? r.x + r.w - S(24) - bw : r.x + r.w - S(36) - 2 * bw;
    return (SDL_Rect){ x, r.y + r.h - S(20) - bh, bw, bh };
}

static void input_draw(Sheet *s)
{
    InputSheet *in = (InputSheet *)s;
    const Theme *t = theme();
    input_layout(s);
    SDL_Rect c = panel_draw(s, in->title, NULL);
    int x = c.x + S(24), w = c.w - S(48);
    gfx_text(app.f_small, in->hint, x, c.y + S(12), t->dim, ALIGN_LEFT, w);
    int by = c.y + S(38), bh = input_box_h(in);
    gfx_round(x, by, w, bh, S(10), t->pill);
    char shown[4096 + 8];
    if (in->flags & INPUT_SECRET) {
        int n = utf8_count(in->text);
        int k = 0;
        for (int i = 0; i < n && k < 4000; i++) {
            memcpy(shown + k, "\xE2\x80\xA2", 3);
            k += 3;
        }
        shown[k] = 0;
    } else {
        snprintf(shown, sizeof shown, "%s", in->text);
    }
    Uint32 blink = (SDL_GetTicks() / 530) % 2;
    if (in->flags & INPUT_MULTILINE) {
        char tmp[4096 + 8];
        snprintf(tmp, sizeof tmp, "%s%s", shown, blink ? "|" : " ");
        Flow fl = { app.f_normal, NULL, t->text, t->text, 0, 0, S(4), (bh - S(16)) / (gfx_font_h(app.f_normal) + S(4)) };
        gfx_flow(&fl, tmp, x + S(12), by + S(8), w - S(24), 1);
    } else {
        char before[4096];
        int cur = in->flags & INPUT_SECRET ? utf8_count(in->text) * 3 : in->cursor;
        snprintf(before, sizeof before, "%.*s", cur, shown);
        int bw = gfx_text_w(app.f_large, before);
        int off = MAX(0, bw - (w - S(30)));
        SDL_Rect clip = { x + S(4), by, w - S(8), bh };
        SDL_RenderSetClipRect(app.ren, &clip);
        gfx_text(app.f_large, shown, x + S(12) - off, by + S(9), t->text, ALIGN_LEFT, 0);
        if (blink)
            gfx_fill(x + S(12) - off + bw, by + S(8), S(2), bh - S(16), t->accent);
        SDL_RenderSetClipRect(app.ren, NULL);
    }
    for (int i = 0; i < 2; i++) {
        SDL_Rect b = input_button(in, i);
        if (i) {
            gfx_round(b.x, b.y, b.w, b.h, b.h / 2, t->accent);
            gfx_text(app.f_bold, _("OK"), b.x + b.w / 2, b.y + (b.h - gfx_font_h(app.f_bold)) / 2, (SDL_Color){ 255, 255, 255, 255 },
                     ALIGN_CENTER, 0);
        } else {
            gfx_round(b.x, b.y, b.w, b.h, b.h / 2, t->pill);
            gfx_text(app.f_bold, _("Cancel"), b.x + b.w / 2, b.y + (b.h - gfx_font_h(app.f_bold)) / 2, t->accent,
                     ALIGN_CENTER, 0);
        }
    }
}

static void input_submit(InputSheet *in)
{
    char *text = xstrdup(in->text);
    InputFn fn = in->fn;
    void *ctx = in->ctx;
    sheet_close(&in->base);
    if (fn)
        fn(ctx, text);
    free(text);
}

static void input_insert(InputSheet *in, const char *s)
{
    for (const char *p = s; *p;) {
        int cp;
        int k = utf8_decode(p, &cp);
        if (k <= 0)
            break;
        int ok = 1;
        if (in->flags & INPUT_NUMBER)
            ok = (cp >= '0' && cp <= '9') || cp == '%';
        if (cp == '\n' && !(in->flags & INPUT_MULTILINE))
            ok = 0;
        if (cp == '\r' || cp == '\t')
            ok = 0;
        size_t len = strlen(in->text);
        if (ok && len + (size_t)k < sizeof in->text - 1) {
            memmove(in->text + in->cursor + k, in->text + in->cursor, len - (size_t)in->cursor + 1);
            memcpy(in->text + in->cursor, p, (size_t)k);
            in->cursor += k;
        }
        p += k;
    }
    app.dirty = 1;
}

static int input_event(Sheet *s, const SDL_Event *e)
{
    InputSheet *in = (InputSheet *)s;
    int x, y;
    switch (e->type) {
    case SDL_TEXTINPUT:
        input_insert(in, e->text.text);
        return 1;
    case SDL_KEYDOWN: {
        SDL_Keycode k = e->key.keysym.sym;
        Uint16 mod = e->key.keysym.mod;
        int len = (int)strlen(in->text);
        app.dirty = 1;
        if (k == SDLK_ESCAPE)
            return 0;
        if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
            if ((in->flags & INPUT_MULTILINE) && (mod & KMOD_SHIFT))
                input_insert(in, "\n");
            else
                input_submit(in);
        } else if (k == SDLK_BACKSPACE && in->cursor > 0) {
            int p = utf8_prev(in->text, in->cursor);
            memmove(in->text + p, in->text + in->cursor, (size_t)(len - in->cursor + 1));
            in->cursor = p;
        } else if (k == SDLK_DELETE && in->cursor < len) {
            int cp;
            int n = utf8_decode(in->text + in->cursor, &cp);
            memmove(in->text + in->cursor, in->text + in->cursor + n, (size_t)(len - in->cursor - n + 1));
        } else if (k == SDLK_LEFT && in->cursor > 0) {
            in->cursor = utf8_prev(in->text, in->cursor);
        } else if (k == SDLK_RIGHT && in->cursor < len) {
            int cp;
            in->cursor += utf8_decode(in->text + in->cursor, &cp);
        } else if (k == SDLK_HOME) {
            in->cursor = 0;
        } else if (k == SDLK_END) {
            in->cursor = len;
        } else if (k == SDLK_v && (mod & KMOD_CTRL)) {
            char *clip = SDL_GetClipboardText();
            if (clip) {
                input_insert(in, clip);
                SDL_free(clip);
            }
        } else if (k == SDLK_u && (mod & KMOD_CTRL)) {
            in->text[0] = 0;
            in->cursor = 0;
        }
        return 1;
    }
    case SDL_MOUSEBUTTONUP:
        gfx_mouse(e, &x, &y);
        if (panel_close_hit(s, x, y)) {
            sheet_close(s);
        } else {
            SDL_Rect cancel = input_button(in, 0), ok = input_button(in, 1);
            if (gfx_hit(&ok, x, y))
                input_submit(in);
            else if (gfx_hit(&cancel, x, y))
                sheet_close(s);
        }
        return 1;
    }
    return 1;
}

static int input_idle(Sheet *s)
{
    (void)s;
    static Uint32 last;
    Uint32 phase = SDL_GetTicks() / 530;
    if (phase != last) {
        last = phase;
        app.dirty = 1;
    }
    return 0;
}

static const SheetClass INPUT_CLASS = { input_layout, input_draw, input_event, input_idle, NULL };

void input_open(const char *title, const char *hint, const char *initial, int flags, InputFn fn, void *ctx)
{
    InputSheet *in = xcalloc(1, sizeof *in);
    in->base.cls = &INPUT_CLASS;
    in->base.flags = SHEET_DIM | SHEET_DISMISS_OUTSIDE;
    snprintf(in->title, sizeof in->title, "%s", title);
    snprintf(in->hint, sizeof in->hint, "%s", hint ? hint : "");
    snprintf(in->text, sizeof in->text, "%s", initial ? initial : "");
    in->cursor = (int)strlen(in->text);
    in->flags = flags;
    in->fn = fn;
    in->ctx = ctx;
    SDL_FlushEvent(SDL_TEXTINPUT);
    SDL_StartTextInput();
    sheet_push(&in->base);
}

typedef struct {
    Sheet base;
    char title[160];
    OptionRow rows[16];
    int n;
    int sel;
    OptionsFn fn;
    void *ctx;
} OptionsSheet;

static int option_row_h(void)
{
    return gfx_font_h(app.f_normal) + S(30);
}

static void options_layout(Sheet *s)
{
    OptionsSheet *o = (OptionsSheet *)s;
    s->r = panel_rect(660, panel_header_h() + o->n * option_row_h() + S(20));
}

static int is_stepper(const OptionRow *r)
{
    return r->count > 4;
}

static SDL_Rect option_control(const OptionsSheet *o, int i)
{
    SDL_Rect r = o->base.r;
    int y = r.y + panel_header_h() + S(10) + i * option_row_h();
    int lw = r.w * 36 / 100;
    return (SDL_Rect){ r.x + lw, y + S(6), r.w - lw - S(22), option_row_h() - S(12) };
}

static SDL_Rect option_segment(const OptionsSheet *o, int i, int k)
{
    SDL_Rect c = option_control(o, i);
    const OptionRow *row = &o->rows[i];
    if (is_stepper(row)) {
        int bw = c.h + S(10);
        if (k == 0)
            return (SDL_Rect){ c.x, c.y, bw, c.h };
        return (SDL_Rect){ c.x + c.w - bw, c.y, bw, c.h };
    }
    int sw = c.w / row->count;
    return (SDL_Rect){ c.x + k * sw, c.y, sw, c.h };
}

static int is_switch(const OptionRow *r)
{
    return r->count == 2 && !strcmp(_(r->choices[0]), _("No")) && !strcmp(_(r->choices[1]), _("Yes"));
}

static SDL_Rect option_switch(const OptionsSheet *o, int i)
{
    SDL_Rect c = option_control(o, i);
    return (SDL_Rect){ c.x + c.w - S(51), c.y + (c.h - S(31)) / 2, S(51), S(31) };
}

static void options_draw(Sheet *s)
{
    OptionsSheet *o = (OptionsSheet *)s;
    const Theme *t = theme();
    options_layout(s);
    panel_draw(s, o->title, _("Arrows ↑↓ choose · ←→ adjust"));
    int fh = gfx_font_h(app.f_normal), fsh = gfx_font_h(app.f_small);
    SDL_Color white = gfx_is_dark() ? (SDL_Color){ 99, 99, 102, 255 } : (SDL_Color){ 255, 255, 255, 255 };
    for (int i = 0; i < o->n; i++) {
        const OptionRow *row = &o->rows[i];
        SDL_Rect c = option_control(o, i);
        int y = c.y - S(6);
        if (i == o->sel)
            gfx_round(s->r.x + S(10), y, s->r.w - S(20), option_row_h(), S(10), gfx_mix(t->paper, t->pill, 0.7f));
        else if (i + 1 < o->n && i + 1 != o->sel)
            gfx_fill(s->r.x + S(24), y + option_row_h() - 1, s->r.w - S(48), 1, gfx_mix(t->paper, t->line, 0.6f));
        gfx_text(app.f_normal, _(row->label), s->r.x + S(24), y + (option_row_h() - fh) / 2, t->text, ALIGN_LEFT,
                 c.x - s->r.x - S(36));
        int v = *row->value;
        if (is_switch(row)) {
            SDL_Rect sw = option_switch(o, i);
            gfx_switch(sw.x, sw.y, v == 1, -1);
        } else if (is_stepper(row)) {
            SDL_Rect a = option_segment(o, i, 0), b = option_segment(o, i, 1);
            gfx_round(a.x, a.y, a.w, a.h, S(9), t->pill);
            gfx_round(b.x, b.y, b.w, b.h, S(9), t->pill);
            SDL_Color on = t->text, offc = gfx_mix(t->pill, t->dim, 0.5f);
            gfx_line(a.x + a.w / 2.0f - S(7), a.y + a.h / 2.0f, a.x + a.w / 2.0f + S(7), a.y + a.h / 2.0f, (float)S(2), v > 0 ? on : offc);
            SDL_Color pc = v < row->count - 1 ? on : offc;
            gfx_line(b.x + b.w / 2.0f - S(7), b.y + b.h / 2.0f, b.x + b.w / 2.0f + S(7), b.y + b.h / 2.0f, (float)S(2), pc);
            gfx_line(b.x + b.w / 2.0f, b.y + b.h / 2.0f - S(7), b.x + b.w / 2.0f, b.y + b.h / 2.0f + S(7), (float)S(2), pc);
            gfx_text(app.f_bold, _(row->choices[v]), c.x + c.w / 2, c.y + (c.h - gfx_font_h(app.f_bold)) / 2 - S(3), t->text,
                     ALIGN_CENTER, c.w - a.w - b.w - S(8));
            int span = c.w - a.w - b.w - S(40);
            int bx = c.x + c.w / 2 - span / 2, byy = c.y + c.h - S(5);
            gfx_round(bx, byy, span, S(3), S(1), gfx_mix(t->pill, t->line, 0.5f));
            gfx_round(bx, byy, MAX(S(3), span * (v + 1) / row->count), S(3), S(1), t->accent);
        } else {
            gfx_round(c.x, c.y, c.w, c.h, S(9), t->pill);
            for (int k = 0; k < row->count; k++) {
                SDL_Rect g = option_segment(o, i, k);
                if (k == v) {
                    gfx_soft_shadow(g.x + S(2), g.y + S(2), g.w - S(4), g.h - S(4), S(7), S(6), S(2), 40);
                    gfx_round(g.x + S(2), g.y + S(2), g.w - S(4), g.h - S(4), S(7), white);
                } else if (k > 0 && k - 1 != v) {
                    gfx_fill(g.x, g.y + S(8), 1, g.h - S(16), gfx_mix(t->pill, t->dim, 0.35f));
                }
                gfx_text(k == v ? app.f_small_bold : app.f_small, _(row->choices[k]), g.x + g.w / 2, g.y + (g.h - fsh) / 2,
                         t->text, ALIGN_CENTER, g.w - S(8));
            }
        }
    }
}

static void options_set(OptionsSheet *o, int i, int v)
{
    OptionRow *row = &o->rows[i];
    v = CLAMP(v, 0, row->count - 1);
    if (*row->value == v)
        return;
    *row->value = v;
    store_touch();
    if (o->fn)
        o->fn(o->ctx, i);
    app.dirty = 1;
}

static int options_event(Sheet *s, const SDL_Event *e)
{
    OptionsSheet *o = (OptionsSheet *)s;
    int x, y;
    switch (e->type) {
    case SDL_KEYDOWN:
        switch (e->key.keysym.sym) {
        case SDLK_UP: o->sel = (o->sel + o->n - 1) % o->n; break;
        case SDLK_DOWN:
        case SDLK_TAB: o->sel = (o->sel + 1) % o->n; break;
        case SDLK_LEFT: options_set(o, o->sel, *o->rows[o->sel].value - 1); break;
        case SDLK_RIGHT: options_set(o, o->sel, *o->rows[o->sel].value + 1); break;
        case SDLK_RETURN:
        case SDLK_KP_ENTER: sheet_close(s); break;
        default: return 0;
        }
        app.dirty = 1;
        return 1;
    case SDL_MOUSEBUTTONUP:
        gfx_mouse(e, &x, &y);
        if (panel_close_hit(s, x, y)) {
            sheet_close(s);
            return 1;
        }
        for (int i = 0; i < o->n; i++) {
            OptionRow *row = &o->rows[i];
            if (is_switch(row)) {
                SDL_Rect sw = option_switch(o, i);
                sw.x -= S(8);
                sw.w += S(16);
                if (gfx_hit(&sw, x, y)) {
                    o->sel = i;
                    options_set(o, i, !*row->value);
                }
                continue;
            }
            if (is_stepper(row)) {
                SDL_Rect a = option_segment(o, i, 0), b = option_segment(o, i, 1);
                if (gfx_hit(&a, x, y))
                    options_set(o, i, *row->value - 1);
                else if (gfx_hit(&b, x, y))
                    options_set(o, i, *row->value + 1);
                else
                    continue;
                o->sel = i;
            } else {
                for (int k = 0; k < row->count; k++) {
                    SDL_Rect g = option_segment(o, i, k);
                    if (gfx_hit(&g, x, y)) {
                        o->sel = i;
                        options_set(o, i, k);
                    }
                }
            }
        }
        app.dirty = 1;
        return 1;
    }
    return 1;
}

static void options_destroy(Sheet *s)
{
    OptionsSheet *o = (OptionsSheet *)s;
    if (o->fn)
        o->fn(o->ctx, -1);
}

static const SheetClass OPTIONS_CLASS = { options_layout, options_draw, options_event, NULL, options_destroy };

void options_open(const char *title, const OptionRow *rows, int n, OptionsFn fn, void *ctx)
{
    OptionsSheet *o = xcalloc(1, sizeof *o);
    o->base.cls = &OPTIONS_CLASS;
    o->base.flags = SHEET_DIM | SHEET_DISMISS_OUTSIDE;
    snprintf(o->title, sizeof o->title, "%s", title);
    o->n = MIN(n, COUNTOF(o->rows));
    memcpy(o->rows, rows, (size_t)o->n * sizeof *rows);
    o->fn = fn;
    o->ctx = ctx;
    sheet_push(&o->base);
}

typedef struct {
    Sheet base;
    char title[256];
    char subtitle[256];
    char *body;
    VEC(char *) lines;
    int wrapped_w;
    int top;
} TextSheet;

static void text_free_lines(TextSheet *ts)
{
    for (int i = 0; i < ts->lines.n; i++)
        free(ts->lines.v[i]);
    ts->lines.n = 0;
}

static void text_wrap(TextSheet *ts, int w)
{
    if (ts->wrapped_w == w)
        return;
    text_free_lines(ts);
    ts->wrapped_w = w;
    const char *p = ts->body;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t plen = nl ? (size_t)(nl - p) : strlen(p);
        char *para = xstrndup(p, plen);
        if (!*para) {
            vec_push(&ts->lines, xstrdup(""));
        } else {
            Str line = { 0 };
            char *save = NULL;
            for (char *word = strtok_r(para, " ", &save); word; word = strtok_r(NULL, " ", &save)) {
                size_t before = line.n;
                if (line.n)
                    str_putc(&line, ' ');
                str_puts(&line, word);
                if (gfx_text_w(app.f_normal, line.s) > w && before > 0) {
                    line.s[before] = 0;
                    line.n = before;
                    vec_push(&ts->lines, str_take(&line));
                    str_puts(&line, word);
                }
                while (line.n && gfx_text_w(app.f_normal, line.s) > w) {
                    int cut = MAX(1, gfx_fit(app.f_normal, line.s, w));
                    vec_push(&ts->lines, xstrndup(line.s, (size_t)cut));
                    char *rest = xstrdup(line.s + cut);
                    str_clear(&line);
                    str_puts(&line, rest);
                    free(rest);
                }
            }
            vec_push(&ts->lines, str_take(&line));
        }
        free(para);
        p += plen + (nl ? 1 : 0);
    }
}

static int text_line_h(void)
{
    return gfx_font_h(app.f_normal) + S(5);
}

static void text_layout(Sheet *s)
{
    TextSheet *ts = (TextSheet *)s;
    s->r = panel_rect(700, app.h);
    text_wrap(ts, s->r.w - S(56));
    int want = panel_header_h() + ts->lines.n * text_line_h() + S(40);
    s->r = panel_rect(700, MAX(want, S(220)));
}

static int text_visible(TextSheet *ts)
{
    return MAX(1, (ts->base.r.h - panel_header_h() - S(36)) / text_line_h());
}

static void text_draw(Sheet *s)
{
    TextSheet *ts = (TextSheet *)s;
    const Theme *t = theme();
    text_layout(s);
    SDL_Rect c = panel_draw(s, ts->title, ts->subtitle);
    int vis = text_visible(ts);
    ts->top = CLAMP(ts->top, 0, MAX(0, ts->lines.n - vis));
    for (int i = 0; i < vis && ts->top + i < ts->lines.n; i++)
        gfx_text(app.f_normal, ts->lines.v[ts->top + i], c.x + S(28), c.y + S(16) + i * text_line_h(), t->text,
                 ALIGN_LEFT, 0);
    if (ts->lines.n > vis) {
        int th = vis * text_line_h();
        int kh = MAX(S(24), th * vis / ts->lines.n);
        int ky = c.y + S(16) + (th - kh) * ts->top / MAX(1, ts->lines.n - vis);
        gfx_round(c.x + c.w - S(10), ky, S(4), kh, S(2), t->line);
    }
}

static int text_event(Sheet *s, const SDL_Event *e)
{
    TextSheet *ts = (TextSheet *)s;
    int vis = text_visible(ts), x, y;
    switch (e->type) {
    case SDL_KEYDOWN:
        switch (e->key.keysym.sym) {
        case SDLK_UP: ts->top--; break;
        case SDLK_DOWN: ts->top++; break;
        case SDLK_PAGEUP: ts->top -= vis - 1; break;
        case SDLK_PAGEDOWN:
        case SDLK_SPACE: ts->top += vis - 1; break;
        case SDLK_HOME: ts->top = 0; break;
        case SDLK_END: ts->top = ts->lines.n; break;
        case SDLK_RETURN: sheet_close(s); break;
        case SDLK_c:
            if (e->key.keysym.mod & KMOD_CTRL) {
                SDL_SetClipboardText(ts->body);
                gfx_toast(_("Text copied"));
            }
            break;
        default: return 0;
        }
        app.dirty = 1;
        return 1;
    case SDL_MOUSEWHEEL:
        ts->top -= e->wheel.y * 3;
        app.dirty = 1;
        return 1;
    case SDL_MOUSEBUTTONUP:
        gfx_mouse(e, &x, &y);
        if (panel_close_hit(s, x, y))
            sheet_close(s);
        return 1;
    }
    return 1;
}

static void text_destroy(Sheet *s)
{
    TextSheet *ts = (TextSheet *)s;
    text_free_lines(ts);
    vec_free(&ts->lines);
    free(ts->body);
}

static const SheetClass TEXT_CLASS = { text_layout, text_draw, text_event, NULL, text_destroy };

void text_open(const char *title, const char *subtitle, const char *body)
{
    TextSheet *ts = xcalloc(1, sizeof *ts);
    ts->base.cls = &TEXT_CLASS;
    ts->base.flags = SHEET_DIM | SHEET_DISMISS_OUTSIDE;
    snprintf(ts->title, sizeof ts->title, "%s", title);
    snprintf(ts->subtitle, sizeof ts->subtitle, "%s", subtitle ? subtitle : "");
    ts->body = xstrdup(body);
    ts->wrapped_w = -1;
    sheet_push(&ts->base);
}

static struct {
    ConfirmFn fn;
    void *ctx;
} pending_confirm;

static void confirm_chosen(void *ctx, int id)
{
    (void)ctx;
    if (id == 1 && pending_confirm.fn)
        pending_confirm.fn(pending_confirm.ctx);
    pending_confirm.fn = NULL;
}

void confirm_open(const char *question, const char *yes, ConfirmFn fn, void *ctx)
{
    pending_confirm.fn = fn;
    pending_confirm.ctx = ctx;
    MenuSheet *m = menu_new(question, confirm_chosen, NULL);
    menu_add(m, 1, yes, NULL);
    menu_add(m, 0, _("Cancel"), _("Esc"));
    menu_show(m);
}
