#include "library_int.h"

#include "core/notify.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define FLAME_RGB ((SDL_Color){ 236, 112, 36, 255 })
#define GOOD_RGB ((SDL_Color){ 46, 160, 90, 255 })

static struct {
    int scroll;
    int content_h;
    SDL_Rect settings_btn;
    SDL_Rect remind_btn;
    SDL_Rect test_btn;
    SDL_Rect continue_btn;
} H;

static const int GOAL_MINUTES[] = { 0, 5, 10, 15, 20, 30, 45, 60, 90, 120 };
static const int YEAR_GOALS[] = { 0, 4, 6, 12, 18, 24, 36, 52, 75, 100 };

static int nearest(const int *v, int n, int x)
{
    int best = 0;
    for (int i = 1; i < n; i++)
        if (abs(v[i] - x) < abs(v[best] - x))
            best = i;
    return best;
}

static struct {
    int goal, year, on, time, streak, weekly;
    int was_on, was_time, was_streak;
} O;

static void settings_changed(void *ctx, int row)
{
    (void)ctx;
    db.set.goal_minutes = GOAL_MINUTES[CLAMP(O.goal, 0, (int)COUNTOF(GOAL_MINUTES) - 1)];
    db.set.year_goal = YEAR_GOALS[CLAMP(O.year, 0, (int)COUNTOF(YEAR_GOALS) - 1)];
    db.set.remind_on = O.on;
    db.set.remind_hour = O.time / 4;
    db.set.remind_minute = (O.time % 4) * 15;
    db.set.remind_streak = O.streak;
    db.set.remind_weekly = O.weekly;
    store_touch();
    app.dirty = 1;
    if (row >= 0)
        return;
    int changed = O.on != O.was_on || (O.on && (O.time != O.was_time || O.streak != O.was_streak));
    if (!changed)
        return;
    char msg[512];
    notify_schedule(db.set.remind_on, msg, sizeof msg);
    gfx_toast("%s", msg);
}

void habits_settings_open(void)
{
    static char goal_buf[COUNTOF(GOAL_MINUTES)][32], year_buf[COUNTOF(YEAR_GOALS)][48];
    static const char *GOALS[COUNTOF(GOAL_MINUTES)], *YEARS[COUNTOF(YEAR_GOALS)], *ONOFF[2];
    for (size_t i = 0; i < COUNTOF(GOAL_MINUTES); i++) {
        if (GOAL_MINUTES[i])
            habits_short_duration(GOAL_MINUTES[i] * 60L, goal_buf[i], sizeof goal_buf[i]);
        else
            snprintf(goal_buf[i], sizeof goal_buf[i], "%s", _("Off"));
        GOALS[i] = goal_buf[i];
    }
    for (size_t i = 0; i < COUNTOF(YEAR_GOALS); i++) {
        if (YEAR_GOALS[i])
            trnf(year_buf[i], sizeof year_buf[i], "%d book", "%d books", YEAR_GOALS[i]);
        else
            snprintf(year_buf[i], sizeof year_buf[i], "%s", _("Off"));
        YEARS[i] = year_buf[i];
    }
    ONOFF[0] = _("No");
    ONOFF[1] = _("Yes");
    static char times[96][8];
    static const char *time_ptrs[96];
    for (int i = 0; i < 96; i++) {
        snprintf(times[i], sizeof times[i], "%02d:%02d", i / 4, (i % 4) * 15);
        time_ptrs[i] = times[i];
    }
    O.goal = nearest(GOAL_MINUTES, COUNTOF(GOAL_MINUTES), db.set.goal_minutes);
    O.year = nearest(YEAR_GOALS, COUNTOF(YEAR_GOALS), db.set.year_goal);
    O.on = db.set.remind_on;
    O.time = CLAMP(db.set.remind_hour * 4 + (db.set.remind_minute + 7) / 15, 0, 95);
    O.streak = db.set.remind_streak;
    O.weekly = db.set.remind_weekly;
    O.was_on = O.on;
    O.was_time = O.time;
    O.was_streak = O.streak;
    OptionRow rows[] = {
        { _("Daily goal"), GOALS, COUNTOF(GOALS), &O.goal },
        { _("Yearly goal"), YEARS, COUNTOF(YEARS), &O.year },
        { _("Daily reminder"), ONOFF, 2, &O.on },
        { _("Reminder time"), time_ptrs, 96, &O.time },
        { _("Streak alert"), ONOFF, 2, &O.streak },
        { _("Weekly summary"), ONOFF, 2, &O.weekly },
    };
    options_open(_("Goals and reminders"), rows, COUNTOF(rows), settings_changed, NULL);
}

static void tile_bg(SDL_Rect r)
{
    const Theme *t = theme();
    gfx_round(r.x, r.y + S(1), r.w, r.h, S(14), gfx_mix(t->line, t->canvas, 0.4f));
    gfx_round(r.x, r.y, r.w, r.h, S(14), t->card);
}

static void tile_title(SDL_Rect r, const char *s)
{
    gfx_text(app.f_small_bold, s, r.x + S(18), r.y + S(16), theme()->dim, ALIGN_LEFT, r.w - S(36));
}

static void big_value(int x, int y, const char *value, const char *unit, int max_w)
{
    const Theme *t = theme();
    int w = gfx_text(app.f_title, value, x, y, t->text, ALIGN_LEFT, max_w);
    if (unit)
        gfx_text(app.f_normal, unit, x + w + S(6), y + gfx_font_h(app.f_title) - gfx_font_h(app.f_normal) - S(3), t->dim,
                 ALIGN_LEFT, max_w - w - S(6));
}

static void draw_today(SDL_Rect r, const HabitStats *h)
{
    const Theme *t = theme();
    tile_bg(r);
    tile_title(r, _("TODAY"));
    int rad = MIN(S(38), (r.h - S(60)) / 2), cx = r.x + S(18) + rad, cy = r.y + S(44) + rad;
    float frac = h->goal_secs > 0 ? (float)h->today_secs / (float)h->goal_secs : (h->read_today ? 1.0f : 0.0f);
    habits_ring(cx, cy, rad, S(9), frac, h->goal_met ? GOOD_RGB : t->accent, gfx_mix(t->line, t->card, 0.2f));
    char v[16];
    snprintf(v, sizeof v, "%ld", h->today_secs / 60);
    gfx_text(app.f_title, v, cx, cy - gfx_font_h(app.f_title) / 2 - S(6), t->text, ALIGN_CENTER, 0);
    gfx_text(app.f_small, _("min"), cx, cy + S(10), t->dim, ALIGN_CENTER, 0);
    int x = cx + rad + S(16), w = r.x + r.w - x - S(12);
    char line[96];
    if (h->goal_secs <= 0)
        snprintf(line, sizeof line, "%s", _("no goal"));
    else
        snprintf(line, sizeof line, _("of %ld min"), h->goal_secs / 60);
    gfx_text(app.f_bold, line, x, cy - gfx_font_h(app.f_bold) - S(2), t->text, ALIGN_LEFT, w);
    if (h->goal_met) {
        snprintf(line, sizeof line, "%s", _("Goal met!"));
    } else if (h->goal_secs > 0) {
        char left[32];
        habits_short_duration(MAX(60, h->goal_secs - h->today_secs), left, sizeof left);
        snprintf(line, sizeof line, _("%s to go"), left);
    } else {
        snprintf(line, sizeof line, _("%d pages this week"), h->week_pages);
    }
    gfx_text(app.f_small, line, x, cy + S(4), h->goal_met ? GOOD_RGB : t->dim, ALIGN_LEFT, w);
}

static void draw_streak(SDL_Rect r, const HabitStats *h)
{
    const Theme *t = theme();
    tile_bg(r);
    tile_title(r, _("STREAK"));
    SDL_Color fc = h->read_today ? FLAME_RGB : t->dim;
    gfx_icon(ICON_FLAME, r.x + S(34), r.y + S(66), S(34), fc);
    char v[16];
    snprintf(v, sizeof v, "%d", h->streak);
    big_value(r.x + S(60), r.y + S(46), v, trn("day", "days", h->streak), r.w - S(78));
    char line[96];
    if (h->streak_at_risk)
        snprintf(line, sizeof line, "%s", _("Read today to keep it"));
    else
        snprintf(line, sizeof line, trn("Best: %d day", "Best: %d days", h->best_streak), h->best_streak);
    gfx_text(app.f_small, line, r.x + S(18), r.y + S(96), h->streak_at_risk ? FLAME_RGB : t->dim, ALIGN_LEFT, r.w - S(36));
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    int today = day_index((long)now);
    int n = 7, gap = S(6), dw = MIN(S(26), (r.w - S(36) - gap * (n - 1)) / n), y = r.y + r.h - S(44);
    for (int i = 0; i < n; i++) {
        int d = today - tm.tm_wday + i;
        int x = r.x + S(18) + i * (dw + gap);
        int done = d <= today && habits_day_active(d);
        SDL_Color bg = done ? FLAME_RGB : d == today ? t->pill : gfx_mix(t->line, t->card, 0.3f);
        gfx_disc((float)(x + dw / 2), (float)(y + dw / 2), (float)dw / 2, bg);
        if (done)
            gfx_icon(ICON_CHECK, x + dw / 2, y + dw / 2, dw * 6 / 10, (SDL_Color){ 255, 255, 255, 255 });
        gfx_text(app.f_small, weekday_initial(i), x + dw / 2, y + dw + S(3), d == today ? t->text : t->dim, ALIGN_CENTER, 0);
    }
}

static void draw_year(SDL_Rect r, const HabitStats *h)
{
    const Theme *t = theme();
    tile_bg(r);
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    char title[48];
    snprintf(title, sizeof title, _("%d GOAL"), tm.tm_year + 1900);
    tile_title(r, title);
    char v[16], unit[32];
    snprintf(v, sizeof v, "%d", h->year_finished);
    if (h->year_goal > 0)
        snprintf(unit, sizeof unit, trn("of %d book", "of %d books", h->year_goal), h->year_goal);
    else
        snprintf(unit, sizeof unit, "%s", trn("book finished", "books finished", h->year_finished));
    gfx_icon(ICON_BOOK, r.x + S(34), r.y + S(66), S(30), t->accent);
    big_value(r.x + S(60), r.y + S(46), v, unit, r.w - S(78));
    if (h->year_goal <= 0) {
        gfx_text(app.f_small, _("Set a goal in Goals and reminders"), r.x + S(18), r.y + S(96), t->dim, ALIGN_LEFT, r.w - S(36));
        return;
    }
    float frac = fminf(1.0f, (float)h->year_finished / (float)h->year_goal);
    float expect = (float)tm.tm_yday / 365.0f * (float)h->year_goal;
    char line[96];
    int behind = (int)ceilf(expect - h->year_finished);
    if (h->year_finished >= h->year_goal)
        snprintf(line, sizeof line, "%s", _("Goal reached!"));
    else if (h->year_finished + 0.5f >= expect)
        snprintf(line, sizeof line, "%s", _("On track"));
    else
        snprintf(line, sizeof line, trn("%d book behind pace", "%d books behind pace", behind), behind);
    gfx_text(app.f_small, line, r.x + S(18), r.y + S(96), t->dim, ALIGN_LEFT, r.w - S(36));
    int bx = r.x + S(18), bw = r.w - S(36), by = r.y + r.h - S(30), bh = S(8);
    gfx_round(bx, by, bw, bh, bh / 2, gfx_mix(t->line, t->card, 0.2f));
    if (frac > 0)
        gfx_round(bx, by, MAX(bh, (int)(bw * frac)), bh, bh / 2, frac >= 1 ? GOOD_RGB : t->accent);
    int mx = bx + (int)(bw * fminf(1.0f, (float)tm.tm_yday / 365.0f));
    gfx_fill(mx, by - S(4), S(2), bh + S(8), t->dim);
}

static void draw_week(SDL_Rect r, const HabitStats *h)
{
    const Theme *t = theme();
    tile_bg(r);
    tile_title(r, _("LAST 7 DAYS"));
    char v[32];
    habits_short_duration(h->week_secs, v, sizeof v);
    gfx_text(app.f_title, v, r.x + S(18), r.y + S(46), t->text, ALIGN_LEFT, r.w - S(36));
    char line[96];
    snprintf(line, sizeof line, _("%d of 7 days with reading"), h->week_days);
    gfx_text(app.f_small, line, r.x + S(18), r.y + S(96), t->dim, ALIGN_LEFT, r.w - S(36));
    int today = day_index(now_unix());
    long peak = 60;
    for (int i = 0; i < 7; i++)
        peak = MAX(peak, habits_day_seconds(today - 6 + i));
    int bx = r.x + S(18), bw = r.w - S(36), gap = S(6), w = (bw - gap * 6) / 7, base = r.y + r.h - S(18), hmax = S(34);
    for (int i = 0; i < 7; i++) {
        long s = habits_day_seconds(today - 6 + i);
        int bh = MAX(S(3), (int)(hmax * (double)s / (double)peak));
        SDL_Color c = s >= MAX(60, h->goal_secs) ? t->accent : s ? gfx_mix(t->accent, t->card, 0.5f) : gfx_mix(t->line, t->card, 0.3f);
        gfx_round(bx + i * (w + gap), base - bh, w, bh, S(2), c);
    }
}

static SDL_Color heat_color(long secs, long goal)
{
    const Theme *t = theme();
    if (secs < ACTIVE_DAY_SECS)
        return gfx_mix(t->line, t->card, 0.15f);
    long g = goal > 0 ? goal : 30 * 60;
    float f = fminf(1.0f, (float)secs / (float)g);
    if (f >= 1.0f)
        return t->accent;
    return gfx_mix(t->accent, t->card, 0.75f - 0.5f * f);
}

static int draw_heatmap(int x, int y, int w, const HabitStats *h)
{
    const Theme *t = theme();
    gfx_text(app.f_large, _("Reading calendar"), x, y, t->text, ALIGN_LEFT, w);
    y += gfx_font_h(app.f_large) + S(14);
    SDL_Rect card = { x, y, w, S(196) };
    tile_bg(card);
    int cell = S(15), gap = S(4), left = S(36);
    int cols = CLAMP((w - S(36) - left) / (cell + gap), 4, 53);
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    int today = day_index((long)now);
    int gx = x + S(18) + left, gy = y + S(40);
    for (int r = 0; r < 7; r++)
        if (r % 2 == 0)
            gfx_text(app.f_small, weekday_abbr(r), x + S(18), gy + r * (cell + gap) + (cell - gfx_font_h(app.f_small)) / 2, t->dim,
                     ALIGN_LEFT, left);
    int last_month = -1, last_label = -9;
    for (int c = 0; c < cols; c++) {
        int week_start = today - tm.tm_wday - 7 * (cols - 1 - c);
        time_t ws = (time_t)day_start(week_start) + 12 * 3600;
        struct tm wm;
        localtime_r(&ws, &wm);
        if (wm.tm_mon != last_month && (c == 0 || wm.tm_mday <= 7)) {
            if (c - last_label >= 3 && c < cols - 2) {
                gfx_text(app.f_small, month_abbr(wm.tm_mon), gx + c * (cell + gap), y + S(16), t->dim, ALIGN_LEFT, 0);
                last_label = c;
            }
            last_month = wm.tm_mon;
        }
        for (int r = 0; r < 7; r++) {
            int d = week_start + r;
            if (d > today)
                continue;
            int cx = gx + c * (cell + gap), cy = gy + r * (cell + gap);
            gfx_round(cx, cy, cell, cell, S(3), heat_color(habits_day_seconds(d), h->goal_secs));
            if (d == today)
                gfx_round_frame(cx - S(2), cy - S(2), cell + S(4), cell + S(4), S(4), 1, t->text);
        }
    }
    int ly = gy + 7 * (cell + gap) + S(8);
    int lx = x + w - S(18);
    lx -= gfx_text_w(app.f_small, _("Goal"));
    gfx_text(app.f_small, _("Goal"), lx, ly, t->dim, ALIGN_LEFT, 0);
    long goal = h->goal_secs > 0 ? h->goal_secs : 1800;
    long levels[4] = { goal, goal * 2 / 3, goal / 3, 0 };
    for (int i = 0; i < 4; i++) {
        lx -= cell + gap;
        gfx_round(lx, ly + (gfx_font_h(app.f_small) - cell) / 2, cell, cell, S(3), heat_color(levels[i], h->goal_secs));
    }
    lx -= gfx_text_w(app.f_small, _("Less")) + S(8);
    gfx_text(app.f_small, _("Less"), lx, ly, t->dim, ALIGN_LEFT, 0);
    char line[96];
    char days[48];
    snprintf(line, sizeof line, _("%s with reading · best day: %ld min"),
             trnf(days, sizeof days, "%d day", "%d days", h->active_days), h->best_day_secs / 60);
    gfx_text(app.f_small, line, x + S(18), ly, t->dim, ALIGN_LEFT, lx - x - S(30));
    return y + card.h;
}

static int draw_reminder_card(int x, int y, int w)
{
    const Theme *t = theme();
    SDL_Rect r = { x, y, w, S(92) };
    tile_bg(r);
    int on = db.set.remind_on;
    gfx_disc((float)(x + S(40)), (float)(y + r.h / 2), (float)S(22), on ? t->pill : gfx_mix(t->line, t->card, 0.3f));
    gfx_icon(ICON_BELL, x + S(40), y + r.h / 2, S(22), on ? t->accent : t->dim);
    char title[96], sub[200];
    if (on) {
        snprintf(title, sizeof title, _("Daily reminder at %02d:%02d"), db.set.remind_hour, db.set.remind_minute);
        snprintf(sub, sizeof sub, "%s%s",
                 notify_scheduled() ? _("System notification, even when Kindc is closed")
                                    : _("Shows up while Kindc is open"),
                 db.set.remind_streak ? _(" · streak-at-risk alert") : "");
    } else {
        snprintf(title, sizeof title, "%s", _("Reading reminders are off"));
        snprintf(sub, sizeof sub, "%s", _("Get a notification every day to keep the habit"));
    }
    const char *bl = on ? _("Settings") : _("Turn on reminders");
    int bw = gfx_text_w(app.f_small_bold, bl) + S(32), bh = S(36);
    H.remind_btn = (SDL_Rect){ x + w - bw - S(18), y + (r.h - bh) / 2, bw, bh };
    int tw = gfx_text_w(app.f_small_bold, _("Test")) + S(28);
    H.test_btn = (SDL_Rect){ H.remind_btn.x - tw - S(10), H.remind_btn.y, tw, bh };
    int narrow = H.test_btn.x - (x + S(76)) < S(200);
    if (narrow)
        H.test_btn = (SDL_Rect){ 0, 0, 0, 0 };
    int text_r = (narrow ? H.remind_btn.x : H.test_btn.x) - S(14);
    gfx_text(app.f_bold, title, x + S(76), y + S(22), t->text, ALIGN_LEFT, text_r - x - S(76));
    gfx_text(app.f_small, sub, x + S(76), y + S(26) + gfx_font_h(app.f_bold), t->dim, ALIGN_LEFT, text_r - x - S(76));
    gfx_round(H.remind_btn.x, H.remind_btn.y, bw, bh, bh / 2, on ? gfx_mix(t->card, t->accent, 0.12f) : t->accent);
    gfx_text(app.f_small_bold, bl, H.remind_btn.x + bw / 2, H.remind_btn.y + (bh - gfx_font_h(app.f_small_bold)) / 2,
             on ? t->accent : (SDL_Color){ 255, 255, 255, 255 }, ALIGN_CENTER, 0);
    if (H.test_btn.w) {
        gfx_round(H.test_btn.x, H.test_btn.y, tw, bh, bh / 2, gfx_mix(t->card, t->accent, 0.12f));
        gfx_text(app.f_small_bold, _("Test"), H.test_btn.x + tw / 2, H.test_btn.y + (bh - gfx_font_h(app.f_small_bold)) / 2,
                 t->accent, ALIGN_CENTER, 0);
    }
    return y + r.h;
}

static int draw_badges(int x, int y, int w)
{
    const Theme *t = theme();
    Achievement a[32];
    int n = habits_achievements(a, COUNTOF(a));
    int got = 0;
    for (int i = 0; i < n; i++)
        got += a[i].unlocked != 0;
    gfx_text(app.f_large, _("Achievements"), x, y, t->text, ALIGN_LEFT, w);
    char cnt[32];
    snprintf(cnt, sizeof cnt, _("%d of %d"), got, n);
    gfx_text(app.f_normal, cnt, x + w, y + S(3), t->dim, ALIGN_RIGHT, 0);
    y += gfx_font_h(app.f_large) + S(14);
    int gap = S(12), cols = MAX(1, (w + gap) / (S(250) + gap)), cw = (w - gap * (cols - 1)) / cols, ch = S(84);
    for (int i = 0; i < n; i++) {
        int c = i % cols, r = i / cols;
        SDL_Rect b = { x + c * (cw + gap), y + r * (ch + gap), cw, ch };
        tile_bg(b);
        int done = a[i].unlocked != 0;
        int cx = b.x + S(38), cy = b.y + ch / 2;
        gfx_disc((float)cx, (float)cy, (float)S(22), done ? gfx_mix(FLAME_RGB, t->card, 0.75f) : gfx_mix(t->line, t->card, 0.4f));
        Icon ic = a[i].kind == BADGE_STREAK ? ICON_FLAME : a[i].kind == BADGE_BOOKS ? ICON_BOOK : a[i].kind == BADGE_NOTES ? ICON_NOTE : ICON_TROPHY;
        gfx_icon(ic, cx, cy, S(22), done ? FLAME_RGB : t->dim);
        int tx = b.x + S(72), tw = b.x + b.w - tx - S(14);
        gfx_text(app.f_small_bold, a[i].name, tx, b.y + S(14), done ? t->text : t->dim, ALIGN_LEFT, tw);
        gfx_text(app.f_small, a[i].desc, tx, b.y + S(16) + gfx_font_h(app.f_small_bold), t->dim, ALIGN_LEFT, tw);
        int py = b.y + ch - S(24);
        if (done) {
            char d[64], line[96];
            format_date_short(a[i].unlocked, d, sizeof d);
            snprintf(line, sizeof line, _("Earned on %s"), d);
            gfx_text(app.f_small, line, tx, py - S(4), GOOD_RGB, ALIGN_LEFT, tw);
        } else {
            float f = a[i].target ? (float)a[i].value / (float)a[i].target : 0;
            int bw = tw - S(50);
            gfx_round(tx, py + S(2), bw, S(5), S(2), gfx_mix(t->line, t->card, 0.2f));
            if (f > 0)
                gfx_round(tx, py + S(2), MAX(S(5), (int)(bw * f)), S(5), S(2), t->accent);
            char pr[32];
            if (a[i].kind == BADGE_TIME)
                snprintf(pr, sizeof pr, "%ldh/%ldh", a[i].value / 3600, a[i].target / 3600);
            else
                snprintf(pr, sizeof pr, "%ld/%ld", a[i].value, a[i].target);
            gfx_text(app.f_small, pr, tx + tw, py - S(4), t->dim, ALIGN_RIGHT, S(60));
        }
    }
    return y + ((n + cols - 1) / cols) * (ch + gap);
}

void habits_page_draw(SDL_Rect area)
{
    const Theme *t = theme();
    HabitStats h;
    habits_compute(&h);
    int pad = S(28), x = area.x + pad, w = MIN(area.w - 2 * pad, S(1100));
    int y = area.y + S(18) - H.scroll;
    gfx_text(app.f_title, _("Reading habits"), x, y, t->text, ALIGN_LEFT, w - S(220));
    int bw = gfx_text_w(app.f_small_bold, _("Goals and reminders")) + S(52), bh = S(36);
    H.settings_btn = (SDL_Rect){ x + w - bw, y + S(2), bw, bh };
    if (w > S(460)) {
        int hov = gfx_hit(&H.settings_btn, L.mouse_x, L.mouse_y);
        gfx_round(H.settings_btn.x, H.settings_btn.y, bw, bh, bh / 2, gfx_mix(t->canvas, t->accent, hov ? 0.2f : 0.12f));
        gfx_icon(ICON_BELL, H.settings_btn.x + S(22), H.settings_btn.y + bh / 2, S(16), t->accent);
        gfx_text(app.f_small_bold, _("Goals and reminders"), H.settings_btn.x + S(38),
                 H.settings_btn.y + (bh - gfx_font_h(app.f_small_bold)) / 2, t->accent, ALIGN_LEFT, 0);
    } else {
        H.settings_btn = (SDL_Rect){ 0, 0, 0, 0 };
    }
    y += gfx_font_h(app.f_title) + S(4);
    const char *motto = h.goal_met ? _("Today's goal is done. Nice work!")
                      : h.streak_at_risk ? _("Read a few minutes today so you don't lose your streak.")
                      : h.read_today ? _("You've read today. Keep going until you reach your goal!")
                                     : _("Small sessions every day build a big habit.");
    gfx_text(app.f_normal, motto, x, y, t->dim, ALIGN_LEFT, w);
    y += gfx_font_h(app.f_normal) + S(20);
    int gap = S(14), cols = w >= S(900) ? 4 : w >= S(440) ? 2 : 1, tw = (w - gap * (cols - 1)) / cols, th = S(172);
    void (*tiles[4])(SDL_Rect, const HabitStats *) = { draw_today, draw_streak, draw_year, draw_week };
    for (int i = 0; i < 4; i++) {
        SDL_Rect r = { x + (i % cols) * (tw + gap), y + (i / cols) * (th + gap), tw, th };
        tiles[i](r, &h);
    }
    y += ((4 + cols - 1) / cols) * (th + gap) + S(10);
    y = draw_reminder_card(x, y, w) + S(30);
    y = draw_heatmap(x, y, w, &h) + S(30);
    y = draw_badges(x, y, w) + S(24);
    H.content_h = y + H.scroll - area.y;
}

void habits_page_scroll(int dy)
{
    SDL_Rect area = lib_content();
    H.scroll = CLAMP(H.scroll + dy, 0, MAX(0, H.content_h - area.h));
    app.dirty = 1;
}

static void test_notification(void)
{
    if (!notify_available()) {
        gfx_toast(_("No notification service found (gdbus/notify-send)"));
        return;
    }
    if (notify_run_due(REMIND_DAILY))
        gfx_toast(_("Test notification sent"));
    else
        gfx_toast(_("Could not send the notification"));
}

int habits_page_click(SDL_Rect area, int mx, int my, int button)
{
    (void)area;
    if (button != SDL_BUTTON_LEFT)
        return 0;
    if (H.settings_btn.w && gfx_hit(&H.settings_btn, mx, my)) {
        habits_settings_open();
        return 1;
    }
    if (gfx_hit(&H.remind_btn, mx, my)) {
        habits_settings_open();
        return 1;
    }
    if (H.test_btn.w && gfx_hit(&H.test_btn, mx, my)) {
        test_notification();
        return 1;
    }
    return 0;
}

int habits_page_key(SDL_Keycode k, Uint16 mod)
{
    (void)mod;
    SDL_Rect area = lib_content();
    switch (k) {
    case SDLK_UP: habits_page_scroll(-S(60)); return 1;
    case SDLK_DOWN: habits_page_scroll(S(60)); return 1;
    case SDLK_PAGEUP: habits_page_scroll(-area.h * 3 / 4); return 1;
    case SDLK_PAGEDOWN:
    case SDLK_SPACE: habits_page_scroll(area.h * 3 / 4); return 1;
    case SDLK_HOME: habits_page_scroll(-H.content_h); return 1;
    case SDLK_END: habits_page_scroll(H.content_h); return 1;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
    case SDLK_l: habits_settings_open(); return 1;
    case SDLK_t: test_notification(); return 1;
    }
    return 0;
}

static int last_goal_day = -1;
static int goal_announced;

void habits_after_reading(void)
{
    HabitStats h;
    habits_compute(&h);
    int today = day_index(now_unix());
    if (last_goal_day != today) {
        last_goal_day = today;
        goal_announced = h.goal_met;
    } else if (h.goal_met && !goal_announced) {
        goal_announced = 1;
        gfx_toast(trn("Daily goal met! Streak: %d day", "Daily goal met! Streak: %d days", h.streak), h.streak);
    }
    char names[512];
    int n = habits_award(names, sizeof names);
    if (n == 1)
        gfx_toast(_("Achievement unlocked: %s"), names);
    else if (n > 1)
        gfx_toast(_("%d achievements unlocked: %s"), n, names);
}

void habits_ui_tick(void)
{
    static Uint32 last;
    static int first = 1;
    Uint32 now = SDL_GetTicks();
    if (!first && now - last < 30000)
        return;
    last = now;
    if (first) {
        first = 0;
        HabitStats h;
        habits_compute(&h);
        last_goal_day = day_index(now_unix());
        goal_announced = h.goal_met;
        habits_award(NULL, 0);
        return;
    }
    if (getenv("KINDC_KEYS"))
        return;
    if (db.set.remind_on && notify_run_due(-1) > 0) {
        char title[256], body[1024];
        if (habits_reminder(REMIND_DAILY, title, sizeof title, body, sizeof body))
            gfx_toast("%s", title);
    }
}
