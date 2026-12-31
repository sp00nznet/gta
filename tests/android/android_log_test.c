/* gta2_android_log (src/android/gta2_android_log.c, its host build: the
 * redirect without the logcat copy) against the ways the game ends. Each case
 * runs in a child that starts the log in a fresh folder, writes, and ends as
 * the game can: _exit with a line in stdout (ExitProcess, the watchdog), an
 * unflushed partial line on stderr then _exit (the fault report), SIGKILL
 * (a crash), and the orderly stop. The parent then reads gta2-last.log.
 * A second start must keep the first log as gta2-prev.log. Built and run on
 * the Mac by tools/android/host_tests.sh. */
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "gta2_android_log.h"

static char s_dir[1024];

static int slurp(const char *name, char *out, size_t n) {
    char path[1200];
    snprintf(path, sizeof path, "%s/log/%s", s_dir, name);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    size_t got = fread(out, 1, n - 1, f);
    out[got] = 0;
    fclose(f);
    return 1;
}

enum { EXIT_LINE, STDERR_PARTIAL, KILLED, STOPPED };

static void child(int how) {
    int null = open("/dev/null", O_WRONLY);                  /* stdout after the stop: out of the test's output */
    if (how == STOPPED && null >= 0) dup2(null, STDOUT_FILENO);
    if (null >= 0) close(null);
    if (gta2_android_log_start(s_dir) != 0) _exit(90);
    switch (how) {
    case EXIT_LINE:
        printf("[win32hle] ExitProcess(0)\n");           /* line-buffered: no fflush */
        _exit(0);
    case STDERR_PARTIAL:
        printf("before the fault\n");
        fprintf(stderr, "fault: signal 11 at 0x10, no newline");
        _exit(3);
    case KILLED:
        printf("last line before SIGKILL\n");
        kill(getpid(), SIGKILL);
        _exit(91);
    case STOPPED:
        printf("[android] game returned 1\n");
        gta2_android_log_stop();
        printf("after the stop: not in the file\n");
        exit(1);
    }
}

static int run(int how, const char *want, const char *absent, const char *what) {
    fflush(stdout);
    fflush(stderr);
    pid_t pid = fork();
    if (pid < 0) { perror("fork"); return 1; }
    if (pid == 0) child(how);
    int st;
    waitpid(pid, &st, 0);
    char buf[4096];
    if (!slurp("gta2-last.log", buf, sizeof buf)) {
        fprintf(stderr, "android log: %s: no gta2-last.log\n", what);
        return 1;
    }
    if (!strstr(buf, want)) {
        fprintf(stderr, "android log: %s: \"%s\" not in the file, which holds:\n%s\n", what, want, buf);
        return 1;
    }
    if (absent && strstr(buf, absent)) {
        fprintf(stderr, "android log: %s: \"%s\" is in the file\n", what, absent);
        return 1;
    }
    return 0;
}

int main(void) {
    snprintf(s_dir, sizeof s_dir, "%s/gta2-log-test.XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    if (!mkdtemp(s_dir)) { perror("mkdtemp"); return 1; }
    int bad = 0;
    bad += run(EXIT_LINE, "[win32hle] ExitProcess(0)\n", NULL, "_exit after a stdout line");
    bad += run(STDERR_PARTIAL, "before the fault\nfault: signal 11 at 0x10, no newline", NULL, "_exit after stderr");
    char prev[4096];
    if (!slurp("gta2-prev.log", prev, sizeof prev) || !strstr(prev, "ExitProcess(0)")) {
        fprintf(stderr, "android log: the first run's log is not gta2-prev.log\n");
        bad++;
    }
    bad += run(KILLED, "last line before SIGKILL\n", NULL, "SIGKILL");
    bad += run(STOPPED, "[android] game returned 1\n", "after the stop", "the orderly stop");
    char cmd[1200];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", s_dir);
    if (system(cmd) != 0) fprintf(stderr, "android log: %s left behind\n", s_dir);
    if (bad) return 1;
    printf("android log: 4 endings and the rotation ok\n");
    return 0;
}
