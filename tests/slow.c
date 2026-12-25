/* Loaded into the program (LD_PRELOAD): the disk isn't done with what is written to a memory card until the file SLOW_UNTIL is there.
 * With HURRY the main thread's short waits are over at once, as if what it waits for took longer. */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

int fsync(int file)
{
    char link[32], path[4096];
    const char *until = getenv("SLOW_UNTIL");
    snprintf(link, sizeof link, "/proc/self/fd/%d", file);
    const ssize_t size = readlink(link, path, sizeof path - 1);
    path[size > 0 ? size : 0] = 0;
    /* (a minute at most) */
    if (until && strstr(path, "/cards/"))
        for (int i = 0; i < 1200 && access(until, F_OK); ++i) nanosleep(&(struct timespec){0, 50000000}, NULL);
    return (int)syscall(SYS_fsync, file);
}

int nanosleep(const struct timespec *time, struct timespec *left)
{
    if (getenv("HURRY") && getpid() == (pid_t)syscall(SYS_gettid) && !time->tv_sec && time->tv_nsec == 5000000 &&
        !strncmp(program_invocation_short_name, "dolphin-pogue", 13)) return 0;
    return (int)syscall(SYS_nanosleep, time, left);
}
