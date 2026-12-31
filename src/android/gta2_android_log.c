/* GTA2 on Android (docs/android.md): the log. An app's stdout and stderr go
 * nowhere, so both are pointed straight at files/log/gta2-last.log (the
 * previous run's kept as gta2-prev.log), stdout line-buffered and stderr
 * unbuffered. Each complete line is then in the kernel the moment it is
 * written: it survives the game's _exit paths (ExitProcess, the watchdog,
 * the fault report) and a crash, which a pipe and a reader thread did not.
 * The file is what tools/android/log.sh reads.
 *
 * On Android a thread also copies the file's lines to logcat (tag GTA2,
 * INFO), polling it every 50 ms. That copy is best effort: lines written
 * just before an _exit can miss logcat, never the file. The host build (no
 * logcat) is the redirect alone, which tests/android/android_log_test.c
 * checks on the Mac. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "gta2_android_log.h"

#ifdef __ANDROID__
#include <android/log.h>
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>
#define TAG "GTA2"
#define say(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)
#else
#define say(...) (fprintf(stderr, __VA_ARGS__), fputc('\n', stderr))
#endif

static int s_running;
static int s_saved_out = -1, s_saved_err = -1;

#ifdef __ANDROID__
static pthread_t s_tail;
static int s_tail_fd = -1;
static atomic_int s_tail_stop;

static void emit(char *line, size_t n) {
    line[n] = 0;
    __android_log_write(ANDROID_LOG_INFO, TAG, line);
}

/* The file's lines to logcat as they arrive; at stop, what is left, then out. */
static void *tail(void *arg) {
    (void)arg;
    char buf[4096], line[4096];
    size_t len = 0;
    struct timespec tick = { 0, 50 * 1000 * 1000 };
    for (;;) {
        int stopping = atomic_load(&s_tail_stop);                       /* read before the file: a stop sees everything written before it */
        ssize_t n = read(s_tail_fd, buf, sizeof buf);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) { say("log copy to logcat ended: %s", strerror(errno)); break; }
        if (n == 0) {
            if (stopping) break;
            nanosleep(&tick, NULL);
            continue;
        }
        for (ssize_t i = 0; i < n; i++) {
            if (buf[i] == '\n') { emit(line, len); len = 0; continue; }
            line[len++] = buf[i];
            if (len == sizeof line - 1) { emit(line, len); len = 0; }   /* an overlong line goes in pieces */
        }
    }
    if (len) emit(line, len);                                         /* a last line with no newline */
    return NULL;
}
#endif

int gta2_android_log_start(const char *files_dir) {
    char dir[1024], last[1100], prev[1100];
    snprintf(dir, sizeof dir, "%s/log", files_dir);
    if (mkdir(dir, 0700) != 0 && errno != EEXIST) say("cannot make %s: %s", dir, strerror(errno));
    snprintf(last, sizeof last, "%s/gta2-last.log", dir);
    snprintf(prev, sizeof prev, "%s/gta2-prev.log", dir);
    if (rename(last, prev) != 0 && errno != ENOENT) say("cannot keep %s as %s: %s", last, prev, strerror(errno));
    int fd = open(last, O_WRONLY | O_CREAT | O_APPEND | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) {
        say("cannot write %s: %s", last, strerror(errno));
        return -1;
    }
    fflush(stdout);
    fflush(stderr);
    s_saved_out = fcntl(STDOUT_FILENO, F_DUPFD_CLOEXEC, 3);
    s_saved_err = fcntl(STDERR_FILENO, F_DUPFD_CLOEXEC, 3);
    setvbuf(stdout, NULL, _IOLBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    if (dup2(fd, STDOUT_FILENO) < 0 || dup2(fd, STDERR_FILENO) < 0) {
        int err = errno;
        if (s_saved_out >= 0) dup2(s_saved_out, STDOUT_FILENO);
        if (s_saved_err >= 0) dup2(s_saved_err, STDERR_FILENO);
        close(fd);
        say("cannot point stdout and stderr at %s: %s", last, strerror(err));
        return -1;
    }
    close(fd);                                                        /* fds 1 and 2 hold the file */
    s_running = 1;
#ifdef __ANDROID__
    s_tail_fd = open(last, O_RDONLY | O_CLOEXEC);
    int err = s_tail_fd < 0 ? errno : pthread_create(&s_tail, NULL, tail, NULL);
    if (err) {
        say("no copy of the log to logcat (%s); the file has it all", strerror(err));
        if (s_tail_fd >= 0) close(s_tail_fd);
        s_tail_fd = -1;
    }
#endif
    return 0;
}

void gta2_android_log_stop(void) {
    if (!s_running) return;
    s_running = 0;
    fflush(stdout);
    fflush(stderr);
#ifdef __ANDROID__
    if (s_tail_fd >= 0) {
        atomic_store(&s_tail_stop, 1);
        pthread_join(s_tail, NULL);
        close(s_tail_fd);
        s_tail_fd = -1;
    }
#endif
    if (s_saved_out >= 0) { dup2(s_saved_out, STDOUT_FILENO); close(s_saved_out); }
    if (s_saved_err >= 0) { dup2(s_saved_err, STDERR_FILENO); close(s_saved_err); }
    s_saved_out = s_saved_err = -1;
}
