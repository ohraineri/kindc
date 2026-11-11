#ifndef KINDC_CORE_HABITS_H
#define KINDC_CORE_HABITS_H

#include "store.h"

#define ACTIVE_DAY_SECS 60

typedef struct {
    long today_secs;
    long goal_secs;
    int goal_met;
    int read_today;
    int streak;
    int best_streak;
    int streak_at_risk;
    long week_secs;
    int week_pages;
    int week_days;
    long month_secs;
    long total_secs;
    int year_finished;
    int year_goal;
    int total_finished;
    int goal_days;
    int highlights;
    int notes;
    int vocab;
    long best_day_secs;
    int active_days;
} HabitStats;

typedef struct {
    const char *id;
    const char *name;
    const char *desc;
    int kind;
    long value;
    long target;
    long unlocked;
} Achievement;

enum { BADGE_STREAK, BADGE_BOOKS, BADGE_TIME, BADGE_NOTES, BADGE_GOAL };

typedef enum { REMIND_DAILY, REMIND_STREAK, REMIND_WEEKLY } RemindKind;

void habits_compute(HabitStats *h);
int habits_day_active(int day);
long habits_day_seconds(int day);
int habits_achievements(Achievement *out, int max);
int habits_award(char *names, size_t n);
const BookRec *habits_current_book(void);
int habits_reminder(RemindKind kind, char *title, size_t tn, char *body, size_t bn);
void habits_streak_time(int *hour, int *minute);
void habits_short_duration(long secs, char *out, size_t n);

#endif
