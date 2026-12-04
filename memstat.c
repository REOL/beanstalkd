#include "dat.h"
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>
#include <unistd.h>

// Memory and binlog-disk figures for the stats command.
//
// memstat_tick runs from prottick, the server's periodic tick, and reads the operating system at most once every
// memstat_interval: two small /proc files and one statvfs of the binlog directory, a few microseconds in all. The
// stats command only copies the last reading (with its age), so no command ever waits on this I/O, and nothing here
// touches the binlog files themselves.

Memstat memstat;
int64   memstat_interval = 60 * (int64)1000000000;  // -i SECONDS

#ifdef __linux__
// Reads a small /proc file into buf, NUL-terminated. Returns 0 on failure.
static int
readsmall(const char *path, char *buf, size_t size)
{
    int fd = open(path, O_RDONLY);
    if (fd == -1) return 0;
    ssize_t n = read(fd, buf, size - 1);
    close(fd);
    if (n <= 0) return 0;
    buf[n] = '\0';
    return 1;
}

// Value of a "Key:   1234 kB" line in bytes; 0 if the key is not there. key includes the colon.
static uint64
kbfield(const char *buf, const char *key)
{
    const char *p = strstr(buf, key);
    if (!p) return 0;
    return strtoull(p + strlen(key), NULL, 10) * 1024;
}
#endif

void
memstat_read(Memstat *m, const char *dir)
{
#ifdef __linux__
    char buf[8192];

    if (readsmall("/proc/self/status", buf, sizeof buf)) {
        m->rss = kbfield(buf, "\nVmRSS:");
        m->rss_peak = kbfield(buf, "\nVmHWM:");
    }
    if (readsmall("/proc/meminfo", buf, sizeof buf)) {
        m->system_total = kbfield(buf, "MemTotal:");
        m->system_available = kbfield(buf, "\nMemAvailable:");  // Linux 3.14+; 0 on older kernels
    }
#endif

    struct statvfs v;
    m->disk_total = m->disk_free = 0;
    if (dir && statvfs(dir, &v) == 0) {
        m->disk_total = (uint64)v.f_blocks * v.f_frsize;
        m->disk_free = (uint64)v.f_bavail * v.f_frsize;
    }
}

// Reads the figures when the last reading is memstat_interval old (or the clock went back) and returns the
// nanoseconds until the next reading is due, so prottick can wake up for it. Returns 0 when readings are off.
int64
memstat_tick(int64 now, const char *dir)
{
    if (memstat_interval <= 0) return 0;

    if (!memstat.checked_at || now < memstat.checked_at || now - memstat.checked_at >= memstat_interval) {
        memstat_read(&memstat, dir);
        memstat.checked_at = now;
    }
    return memstat.checked_at + memstat_interval - now;
}
