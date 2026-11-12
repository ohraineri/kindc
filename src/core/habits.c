#include "habits.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

long habits_day_seconds(int day)
{
    DayStat *d = store_day(day, 0);
    return d ? d->seconds : 0;
}

int habits_day_active(int day)
{
    return habits_day_seconds(day) >= ACTIVE_DAY_SECS;
}

void habits_short_duration(long secs, char *out, size_t n)
{
    long m = secs / 60;
    if (m < 60)
        snprintf(out, n, _("%ld min"), m);
    else if (m % 60)
        snprintf(out, n, _("%ld h %02ld min"), m / 60, m % 60);
    else
        snprintf(out, n, _("%ld h"), m / 60);
}

void habits_compute(HabitStats *h)
{
    memset(h, 0, sizeof *h);
    long now = now_unix();
    int today = day_index(now);
    h->goal_secs = db.set.goal_minutes * 60L;
    h->today_secs = habits_day_seconds(today);
    h->read_today = h->today_secs >= ACTIVE_DAY_SECS;
    h->goal_met = h->goal_secs > 0 && h->today_secs >= h->goal_secs;
    for (int d = h->read_today ? today : today - 1; habits_day_active(d); d--)
        h->streak++;
    h->streak_at_risk = !h->read_today && h->streak > 0;
    int run = 0, prev = 0;
    for (int i = 0; i < db.days.n; i++) {
        DayStat *d = &db.days.v[i];
        h->total_secs += d->seconds;
        h->best_day_secs = MAX(h->best_day_secs, d->seconds);
        if (d->day > today - 7) {
            h->week_secs += d->seconds;
            h->week_pages += d->pages;
            h->week_days += d->seconds >= ACTIVE_DAY_SECS;
        }
        if (d->day > today - 30)
            h->month_secs += d->seconds;
        if (h->goal_secs > 0 && d->seconds >= h->goal_secs)
            h->goal_days++;
        if (d->seconds < ACTIVE_DAY_SECS) {
            run = 0;
            continue;
        }
        h->active_days++;
        run = run && prev == d->day - 1 ? run + 1 : 1;
        prev = d->day;
        h->best_streak = MAX(h->best_streak, run);
    }
    h->best_streak = MAX(h->best_streak, h->streak);
    time_t tt = (time_t)now;
    struct tm tm;
    localtime_r(&tt, &tm);
    int year = tm.tm_year;
    h->year_goal = db.set.year_goal;
    for (int i = 0; i < db.books.n; i++) {
        BookRec *b = db.books.v[i];
        for (int k = 0; k < b->ann.n; k++) {
            h->highlights += b->ann.v[k].kind == ANN_HIGHLIGHT;
            h->notes += b->ann.v[k].kind == ANN_NOTE;
        }
        if (!b->finished)
            continue;
        h->total_finished++;
        time_t ft = (time_t)b->finished_at;
        struct tm fm;
        localtime_r(&ft, &fm);
        if (b->finished_at && fm.tm_year == year)
            h->year_finished++;
    }
    h->vocab = db.vocab.n;
}

typedef struct {
    const char *id;
    const char *name;
    const char *desc;
    int kind;
    long target;
} BadgeDef;

static const BadgeDef BADGES[] = {
    { "first-day", N_("First chapter"), N_("Read for the first time"), BADGE_STREAK, 1 },
    { "goal-1", N_("Goal met"), N_("Meet your daily goal"), BADGE_GOAL, 1 },
    { "goal-10", N_("Consistency"), N_("Meet your daily goal on 10 days"), BADGE_GOAL, 10 },
    { "streak-3", N_("On a roll"), N_("Read 3 days in a row"), BADGE_STREAK, 3 },
    { "streak-7", N_("One week"), N_("Read 7 days in a row"), BADGE_STREAK, 7 },
    { "streak-30", N_("Habit formed"), N_("Read 30 days in a row"), BADGE_STREAK, 30 },
    { "streak-100", N_("A hundred days"), N_("Read 100 days in a row"), BADGE_STREAK, 100 },
    { "book-1", N_("The end!"), N_("Finish a book"), BADGE_BOOKS, 1 },
    { "book-5", N_("Avid reader"), N_("Finish 5 books"), BADGE_BOOKS, 5 },
    { "book-12", N_("One a month"), N_("Finish 12 books"), BADGE_BOOKS, 12 },
    { "book-50", N_("Living library"), N_("Finish 50 books"), BADGE_BOOKS, 50 },
    { "hours-10", N_("Ten hours"), N_("Read for 10 hours in total"), BADGE_TIME, 10 * 3600 },
    { "hours-100", N_("A hundred hours"), N_("Read for 100 hours in total"), BADGE_TIME, 100 * 3600 },
    { "marathon", N_("Marathon"), N_("Read 2 hours in a single day"), BADGE_TIME, -2 * 3600 },
    { "highlights-10", N_("Highlighter"), N_("Make 10 highlights or notes"), BADGE_NOTES, 10 },
    { "highlights-100", N_("Annotator"), N_("Make 100 highlights or notes"), BADGE_NOTES, 100 },
    { "vocab-25", N_("Curious"), N_("Look up 25 words in the dictionary"), BADGE_NOTES, -25 },
};

static long badge_value(const BadgeDef *b, const HabitStats *h)
{
    switch (b->kind) {
    case BADGE_STREAK: return b->target == 1 ? h->active_days : h->best_streak;
    case BADGE_GOAL: return h->goal_days;
    case BADGE_BOOKS: return h->total_finished;
    case BADGE_TIME: return b->target < 0 ? h->best_day_secs : h->total_secs;
    case BADGE_NOTES: return b->target < 0 ? h->vocab : h->highlights + h->notes;
    }
    return 0;
}

int habits_achievements(Achievement *out, int max)
{
    HabitStats h;
    habits_compute(&h);
    int n = 0;
    for (size_t i = 0; i < COUNTOF(BADGES) && n < max; i++) {
        const BadgeDef *b = &BADGES[i];
        Achievement *a = &out[n++];
        a->id = b->id;
        a->name = _(b->name);
        a->desc = _(b->desc);
        a->kind = b->kind;
        a->target = b->target < 0 ? -b->target : b->target;
        a->value = MIN(badge_value(b, &h), a->target);
        a->unlocked = store_badge(b->id);
    }
    return n;
}

int habits_award(char *names, size_t n)
{
    HabitStats h;
    habits_compute(&h);
    int got = 0;
    if (names && n)
        names[0] = 0;
    for (size_t i = 0; i < COUNTOF(BADGES); i++) {
        const BadgeDef *b = &BADGES[i];
        long target = b->target < 0 ? -b->target : b->target;
        if (badge_value(b, &h) < target || !store_award_badge(b->id))
            continue;
        if (names && n) {
            size_t len = strlen(names);
            snprintf(names + len, n - len, "%s%s", got ? ", " : "", _(b->name));
        }
        got++;
    }
    return got;
}

const BookRec *habits_current_book(void)
{
    const BookRec *best = NULL;
    for (int i = 0; i < db.books.n; i++) {
        const BookRec *b = db.books.v[i];
        if (b->hidden || b->finished || !b->opened || !path_is_file(b->path))
            continue;
        if (!best || b->opened > best->opened)
            best = b;
    }
    return best;
}

void habits_streak_time(int *hour, int *minute)
{
    int t = db.set.remind_hour * 60 + db.set.remind_minute + 120;
    t = MIN(t, 23 * 60);
    t = MAX(t, db.set.remind_hour * 60 + db.set.remind_minute);
    *hour = t / 60;
    *minute = t % 60;
}

static void book_line(char *out, size_t n)
{
    const BookRec *b = habits_current_book();
    if (!b) {
        snprintf(out, n, "%s", _("Pick a book from your library and read a few pages."));
        return;
    }
    int pct = CLAMP((int)lroundf(b->progress * 100), 0, 100);
    snprintf(out, n, _("Continue “%s” — %d%% read."), b->title ? b->title : path_base(b->path), pct);
}

int habits_reminder(RemindKind kind, char *title, size_t tn, char *body, size_t bn)
{
    HabitStats h;
    habits_compute(&h);
    char line[512], left[48], goal[48];
    book_line(line, sizeof line);
    switch (kind) {
    case REMIND_DAILY:
        if (h.goal_secs > 0 ? h.goal_met : h.read_today)
            return 0;
        habits_short_duration(MAX(60, h.goal_secs - h.today_secs), left, sizeof left);
        habits_short_duration(h.goal_secs, goal, sizeof goal);
        if (h.streak_at_risk) {
            snprintf(title, tn, trn("Keep your %d-day streak", "Keep your %d-day streak", h.streak), h.streak);
            snprintf(body, bn, _("Read today so you don't lose your streak. %s"), line);
        } else if (h.read_today && h.goal_secs > 0) {
            snprintf(title, tn, _("%s left to reach your goal"), left);
            snprintf(body, bn, _("You've already read today; complete your %s daily goal. %s"), goal, line);
        } else {
            snprintf(title, tn, "%s", _("Time to read"));
            if (h.goal_secs > 0)
                snprintf(body, bn, _("Today's goal is %s. %s"), goal, line);
            else
                snprintf(body, bn, _("How about a few pages now? %s"), line);
        }
        return 1;
    case REMIND_STREAK:
        if (!h.streak_at_risk || h.streak < 2)
            return 0;
        snprintf(title, tn, trn("Your %d-day streak ends today", "Your %d-day streak ends today", h.streak), h.streak);
        snprintf(body, bn, _("A few minutes of reading is enough to keep it. %s"), line);
        return 1;
    case REMIND_WEEKLY: {
        char week[48];
        habits_short_duration(h.week_secs, week, sizeof week);
        char days[64], pages[64], streak[64];
        trnf(days, sizeof days, "%d day", "%d days", h.week_days);
        trnf(pages, sizeof pages, "%d page", "%d pages", h.week_pages);
        trnf(streak, sizeof streak, "%d day", "%d days", h.streak);
        snprintf(title, tn, "%s", _("Your reading week"));
        if (h.best_streak > h.streak)
            snprintf(body, bn, _("%s of reading on %s, %s. Current streak: %s."), week, days, pages, streak);
        else
            snprintf(body, bn, _("%s of reading on %s, %s. Current streak: %s (your best)."), week, days, pages, streak);
        return 1;
    }
    }
    return 0;
}
