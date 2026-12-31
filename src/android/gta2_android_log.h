/* GTA2 on Android (docs/android.md): stdout and stderr, which go nowhere in
 * an app, straight into files/log/gta2-last.log, with a best-effort copy on
 * logcat (tag GTA2). */
#ifndef GTA2_ANDROID_LOG_H
#define GTA2_ANDROID_LOG_H

/* Keeps the last run's log as files/log/gta2-prev.log and points fds 1 and 2
 * at a new gta2-last.log (append; stdout line-buffered, stderr unbuffered),
 * so every complete line is in the file as soon as it is written, whatever
 * way the process ends. On Android a thread copies the file's lines to
 * logcat (INFO). 0 on success; -1 (said on logcat) when the file cannot be
 * made the process's stdout and stderr. */
int gta2_android_log_start(const char *files_dir);

/* Flushes stdio, lets the logcat copy finish and puts fds 1 and 2 back. */
void gta2_android_log_stop(void);

#endif
