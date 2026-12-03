#include "picker.h"

#include "document.h"
#include "util.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/wait.h>
#include <unistd.h>

typedef enum { TOOL_ZENITY, TOOL_YAD, TOOL_KDIALOG } ToolKind;

typedef struct {
    pid_t pid;
    int fd;
    Str out;
    PickDone done;
    void *ctx;
} Job;

typedef struct {
    char *v[40];
    int n;
} Args;

static Job job = { .pid = -1, .fd = -1 };
static char tool_name[64];

static void add(Args *a, char *s)
{
    if (a->n < COUNTOF(a->v) - 1)
        a->v[a->n++] = s;
    else
        free(s);
    a->v[a->n] = NULL;
}

static void args_free(Args *a)
{
    for (int i = 0; i < a->n; i++)
        free(a->v[i]);
    a->n = 0;
}

static int desktop_is(const char *name)
{
    const char *de = getenv("XDG_CURRENT_DESKTOP");
    if (!de)
        return 0;
    char *copy = xstrdup(de), *save = NULL;
    int hit = 0;
    for (char *t = strtok_r(copy, ":", &save); t && !hit; t = strtok_r(NULL, ":", &save))
        hit = strcasecmp(t, name) == 0;
    free(copy);
    return hit;
}

static int find(char *path, size_t n, ToolKind *kind)
{
    static const char *const GTK_FIRST[] = { "zenity", "yad", "qarma", "kdialog", NULL };
    static const char *const QT_FIRST[] = { "kdialog", "qarma", "zenity", "yad", NULL };
    const char *env = getenv("KINDC_PICKER");
    const char *const *order = desktop_is("KDE") || desktop_is("LXQt") ? QT_FIRST : GTK_FIRST;
    const char *one[2] = { env, NULL };
    if (env && *env) {
        if (!strcmp(env, "none") || !strcmp(env, "0") || !strcmp(env, "off"))
            return 0;
        order = one;
    }
    for (int i = 0; order[i]; i++) {
        if (!path_find_program(order[i], path, n))
            continue;
        const char *base = path_base(path);
        *kind = strstr(base, "kdialog") ? TOOL_KDIALOG : strstr(base, "yad") ? TOOL_YAD : TOOL_ZENITY;
        snprintf(tool_name, sizeof tool_name, "%s", base);
        return 1;
    }
    return 0;
}

int picker_available(void)
{
    char path[PATH_MAX];
    ToolKind kind;
    return find(path, sizeof path, &kind);
}

const char *picker_tool(void)
{
    return picker_available() ? tool_name : NULL;
}

int picker_busy(void)
{
    return job.pid > 0;
}

static char *patterns(const char *sep)
{
    Str s = { 0 };
    const char *const *ext = doc_extensions();
    for (int i = 0; ext[i]; i++) {
        char up[16];
        size_t k = 0;
        for (; ext[i][k] && k < sizeof up - 1; k++)
            up[k] = (char)toupper((unsigned char)ext[i][k]);
        up[k] = 0;
        str_printf(&s, "%s*%s%s*%s", s.n ? sep : "", ext[i], sep, up);
    }
    return str_take(&s);
}

static char *start_dir(const char *start)
{
    const char *home = getenv("HOME");
    const char *dir = start && path_is_dir(start) ? start : home && path_is_dir(home) ? home : "/";
    size_t n = strlen(dir);
    return xasprintf("%s%s", dir, n && dir[n - 1] == '/' ? "" : "/");
}

static void build(Args *a, const char *tool, ToolKind kind, PickMode mode, const char *title, const char *start)
{
    char *dir = start_dir(start);
    char *pat = patterns(" ");
    const char *label = _("Books and documents");
    const char *all = _("All files");
    add(a, xstrdup(tool));
    if (kind == TOOL_KDIALOG) {
        add(a, xstrdup("--title"));
        add(a, xstrdup(title));
        if (mode == PICK_FOLDER) {
            add(a, xstrdup("--getexistingdirectory"));
            add(a, xstrdup(dir));
        } else {
            add(a, xstrdup("--multiple"));
            add(a, xstrdup("--separate-output"));
            add(a, xstrdup("--getopenfilename"));
            add(a, xstrdup(dir));
            add(a, xasprintf("%s|%s\n*|%s", pat, label, all));
        }
    } else {
        add(a, xstrdup(kind == TOOL_YAD ? "--file" : "--file-selection"));
        add(a, xasprintf("--title=%s", title));
        add(a, xasprintf("--filename=%s", dir));
        add(a, xstrdup("--separator=\n"));
        if (mode == PICK_FOLDER) {
            add(a, xstrdup("--directory"));
        } else {
            add(a, xstrdup("--multiple"));
            add(a, xasprintf("--file-filter=%s | %s", label, pat));
            add(a, xasprintf("--file-filter=%s | *", all));
        }
        if (kind == TOOL_YAD) {
            add(a, xstrdup("--width=900"));
            add(a, xstrdup("--height=620"));
            add(a, xstrdup("--center"));
        }
    }
    free(pat);
    free(dir);
}

int picker_open(PickMode mode, const char *title, const char *start, PickDone done, void *ctx)
{
    char tool[PATH_MAX];
    ToolKind kind;
    if (picker_busy() || !find(tool, sizeof tool, &kind))
        return 0;
    Args a = { 0 };
    build(&a, tool, kind, mode, title, start);
    int fds[2];
    if (pipe(fds) < 0) {
        args_free(&a);
        return 0;
    }
    pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        args_free(&a);
        return 0;
    }
    if (pid == 0) {
        int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) {
            dup2(nul, 0);
            dup2(nul, 2);
        }
        dup2(fds[1], 1);
        close(fds[0]);
        close(fds[1]);
        execv(tool, a.v);
        _exit(127);
    }
    close(fds[1]);
    args_free(&a);
    fcntl(fds[0], F_SETFL, fcntl(fds[0], F_GETFL) | O_NONBLOCK);
    fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    job.pid = pid;
    job.fd = fds[0];
    job.done = done;
    job.ctx = ctx;
    str_clear(&job.out);
    return 1;
}

static int finish(void)
{
    int st = 0;
    while (waitpid(job.pid, &st, 0) < 0 && errno == EINTR)
        ;
    close(job.fd);
    job.pid = -1;
    job.fd = -1;
    int code = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    StrVec paths = { 0 };
    if (code == 0 && job.out.s) {
        char *save = NULL;
        for (char *line = strtok_r(job.out.s, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
            size_t n = strlen(line);
            while (n && (line[n - 1] == '\r' || line[n - 1] == ' '))
                line[--n] = 0;
            if (n)
                vec_push(&paths, xstrdup(line));
        }
    }
    str_free(&job.out);
    PickDone done = job.done;
    void *ctx = job.ctx;
    job.done = NULL;
    job.ctx = NULL;
    int count = code == 0 ? paths.n : code == 1 || code == 252 ? 0 : -1;
    if (done)
        done(ctx, paths.v, count);
    for (int i = 0; i < paths.n; i++)
        free(paths.v[i]);
    vec_free(&paths);
    return 1;
}

int picker_poll(void)
{
    if (!picker_busy())
        return 0;
    char buf[4096];
    for (;;) {
        ssize_t r = read(job.fd, buf, sizeof buf);
        if (r > 0) {
            str_putn(&job.out, buf, (size_t)r);
            continue;
        }
        if (r == 0)
            return finish();
        if (errno == EINTR)
            continue;
        return 0;
    }
}

void picker_cancel(void)
{
    if (!picker_busy())
        return;
    job.done = NULL;
    kill(job.pid, SIGTERM);
    finish();
}
