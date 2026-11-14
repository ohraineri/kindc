#include "notify.h"

#include "habits.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define UNIT "kindc-reminder"

static int run(char *const argv[], int quiet)
{
    char tool[PATH_MAX];
    if (!path_find_program(argv[0], tool, sizeof tool))
        return -1;
    pid_t pid = fork();
    if (pid < 0)
        return -1;
    if (pid == 0) {
        if (quiet) {
            FILE *nul = fopen("/dev/null", "w");
            if (nul) {
                dup2(fileno(nul), 1);
                dup2(fileno(nul), 2);
            }
        }
        execv(tool, argv);
        _exit(127);
    }
    int st = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
        ;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static char *gvariant_string(const char *s)
{
    Str out = { 0 };
    str_putc(&out, '"');
    for (const char *c = s; *c; c++) {
        if (*c == '"' || *c == '\\')
            str_putc(&out, '\\');
        if (*c == '\n') {
            str_puts(&out, "\\n");
            continue;
        }
        str_putc(&out, *c);
    }
    str_putc(&out, '"');
    return str_take(&out);
}

int notify_available(void)
{
    char tool[PATH_MAX];
    return path_find_program("gdbus", tool, sizeof tool) || path_find_program("notify-send", tool, sizeof tool) ||
           path_find_program("dbus-send", tool, sizeof tool);
}

int notify_send(const char *title, const char *body)
{
    if (getenv("KINDC_NOTIFY_LOG")) {
        FILE *f = fopen(getenv("KINDC_NOTIFY_LOG"), "a");
        if (f) {
            fprintf(f, "%s\t%s\n", title, body);
            fclose(f);
        }
        return 1;
    }
    char *t = gvariant_string(title), *b = gvariant_string(body);
    char *gd[] = { "gdbus", "call", "--session", "--dest", "org.freedesktop.Notifications", "--object-path",
                   "/org/freedesktop/Notifications", "--method", "org.freedesktop.Notifications.Notify", "Kindc", "0",
                   "accessories-dictionary", t, b, "[]", "{'desktop-entry': <'kindc'>, 'category': <'reminder'>}",
                   "10000", NULL };
    int ok = run(gd, 1) == 0;
    free(t);
    free(b);
    if (ok)
        return 1;
    char *ns[] = { "notify-send", "-a", "Kindc", "-i", "accessories-dictionary", (char *)title, (char *)body, NULL };
    if (run(ns, 1) == 0)
        return 1;
    char *ts = xasprintf("string:%s", title), *bs = xasprintf("string:%s", body);
    char *ds[] = { "dbus-send", "--session", "--type=method_call", "--dest=org.freedesktop.Notifications",
                   "/org/freedesktop/Notifications", "org.freedesktop.Notifications.Notify", "string:Kindc", "uint32:0",
                   "string:accessories-dictionary", ts, bs, "array:string:", "dict:string:string:", "int32:10000", NULL };
    ok = run(ds, 1) == 0;
    free(ts);
    free(bs);
    return ok;
}

static const char *unit_dir(void)
{
    static char dir[PATH_MAX];
    if (!dir[0]) {
        const char *x = getenv("XDG_CONFIG_HOME");
        if (x && *x)
            snprintf(dir, sizeof dir, "%s/systemd/user", x);
        else
            snprintf(dir, sizeof dir, "%s/.config/systemd/user", getenv("HOME") ? getenv("HOME") : "/tmp");
    }
    return dir;
}

static void unit_path(const char *ext, char *out, size_t n)
{
    snprintf(out, n, "%s/%s.%s", unit_dir(), UNIT, ext);
}

int notify_scheduled(void)
{
    char p[PATH_MAX];
    unit_path("timer", p, sizeof p);
    return path_is_file(p);
}

static int systemctl(const char *a, const char *b, const char *c)
{
    if (getenv("KINDC_NO_SYSTEMD"))
        return 0;
    char *argv[] = { "systemctl", "--user", (char *)a, (char *)b, (char *)c, NULL };
    return run(argv, 1);
}

int notify_schedule(int enable, char *msg, size_t n)
{
    char service[PATH_MAX], timer[PATH_MAX];
    unit_path("service", service, sizeof service);
    unit_path("timer", timer, sizeof timer);
    if (!enable) {
        if (notify_scheduled())
            systemctl("disable", "--now", UNIT ".timer");
        unlink(timer);
        unlink(service);
        systemctl("daemon-reload", NULL, NULL);
        snprintf(msg, n, "%s", _("Reminders turned off"));
        return 1;
    }
    char exe[PATH_MAX];
    ssize_t len = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (len <= 0) {
        snprintf(msg, n, "%s", _("could not find the Kindc executable"));
        return 0;
    }
    exe[len] = 0;
    if (!path_mkdirs(unit_dir())) {
        snprintf(msg, n, _("could not create %s"), unit_dir());
        return 0;
    }
    FILE *f = fopen(service, "w");
    if (!f) {
        snprintf(msg, n, _("could not write %s"), service);
        return 0;
    }
    fprintf(f, "[Unit]\nDescription=Kindc reading reminder\n\n[Service]\nType=oneshot\nExecStart=\"%s\" --reminder\n",
            exe);
    const char *keep[] = { "XDG_DATA_HOME", "XDG_CACHE_HOME" };
    for (size_t i = 0; i < COUNTOF(keep); i++)
        if (getenv(keep[i]) && *getenv(keep[i]))
            fprintf(f, "Environment=\"%s=%s\"\n", keep[i], getenv(keep[i]));
    fclose(f);
    int sh, sm;
    habits_streak_time(&sh, &sm);
    f = fopen(timer, "w");
    if (!f) {
        snprintf(msg, n, _("could not write %s"), timer);
        return 0;
    }
    fprintf(f,
            "[Unit]\nDescription=Kindc daily reading reminders\n\n[Timer]\n"
            "OnCalendar=*-*-* %02d:%02d:00\nOnCalendar=*-*-* %02d:%02d:00\n"
            "Persistent=true\nAccuracySec=1min\n\n[Install]\nWantedBy=timers.target\n",
            db.set.remind_hour, db.set.remind_minute, sh, sm);
    fclose(f);
    if (getenv("KINDC_NO_SYSTEMD")) {
        snprintf(msg, n, _("Daily reminder at %02d:%02d"), db.set.remind_hour, db.set.remind_minute);
        return 1;
    }
    char tool[PATH_MAX];
    if (!path_find_program("systemctl", tool, sizeof tool)) {
        snprintf(msg, n, "%s", _("systemd not found: reminders only appear while Kindc is open"));
        return 0;
    }
    systemctl("daemon-reload", NULL, NULL);
    if (systemctl("enable", "--now", UNIT ".timer") != 0) {
        snprintf(msg, n, "%s", _("could not enable the systemd timer; reminders only appear while Kindc is open"));
        return 0;
    }
    systemctl("restart", UNIT ".timer", NULL);
    snprintf(msg, n, _("Daily reminder at %02d:%02d"), db.set.remind_hour, db.set.remind_minute);
    return 1;
}

static const char *state_file(void)
{
    static char p[PATH_MAX];
    if (!p[0])
        snprintf(p, sizeof p, "%s/reminders.state", dir_data());
    return p;
}

static int sent_today(const char *kind, int day)
{
    FILE *f = fopen(state_file(), "r");
    if (!f)
        return 0;
    char k[32];
    int d, hit = 0;
    while (fscanf(f, "%31s %d", k, &d) == 2)
        hit |= !strcmp(k, kind) && d == day;
    fclose(f);
    return hit;
}

static void mark_sent(const char *kind, int day)
{
    static const char *KINDS[] = { "daily", "streak", "weekly" };
    int days[3] = { 0, 0, 0 };
    FILE *f = fopen(state_file(), "r");
    if (f) {
        char k[32];
        int d;
        while (fscanf(f, "%31s %d", k, &d) == 2)
            for (int i = 0; i < 3; i++)
                if (!strcmp(k, KINDS[i]))
                    days[i] = MAX(days[i], d);
        fclose(f);
    }
    for (int i = 0; i < 3; i++)
        if (!strcmp(kind, KINDS[i]))
            days[i] = day;
    path_mkdirs(dir_data());
    f = fopen(state_file(), "w");
    if (!f)
        return;
    for (int i = 0; i < 3; i++)
        fprintf(f, "%s %d\n", KINDS[i], days[i]);
    fclose(f);
}

static int near(int minutes_now, int hour, int minute)
{
    int d = minutes_now - (hour * 60 + minute);
    return d >= -5 && d <= 90;
}

static int send_kind(RemindKind kind, const char *name, int day)
{
    char title[256], body[1024];
    if (sent_today(name, day) || !habits_reminder(kind, title, sizeof title, body, sizeof body))
        return 0;
    if (!notify_send(title, body))
        return 0;
    mark_sent(name, day);
    return 1;
}

int notify_run_due(int force_kind)
{
    long now = now_unix();
    int day = day_index(now);
    time_t tt = (time_t)now;
    struct tm tm;
    localtime_r(&tt, &tm);
    int mins = tm.tm_hour * 60 + tm.tm_min;
    if (force_kind >= 0) {
        char title[256], body[1024];
        if (!habits_reminder((RemindKind)force_kind, title, sizeof title, body, sizeof body)) {
            const BookRec *b = habits_current_book();
            snprintf(title, sizeof title, "Kindc");
            if (b && b->title)
                snprintf(body, sizeof body, _("Test notification. Current book: %s."), b->title);
            else
                snprintf(body, sizeof body, "%s", _("Test notification."));
        }
        return notify_send(title, body);
    }
    if (!db.set.remind_on)
        return 0;
    int sent = 0;
    if (near(mins, db.set.remind_hour, db.set.remind_minute)) {
        sent += send_kind(REMIND_DAILY, "daily", day);
        if (db.set.remind_weekly && tm.tm_wday == 0)
            sent += send_kind(REMIND_WEEKLY, "weekly", day);
    }
    int sh, smin;
    habits_streak_time(&sh, &smin);
    if (db.set.remind_streak && near(mins, sh, smin) && !near(mins, db.set.remind_hour, db.set.remind_minute))
        sent += send_kind(REMIND_STREAK, "streak", day);
    return sent;
}
