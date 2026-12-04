#include "ct/ct.h"
#include "dat.h"
#include <inttypes.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// Tests for the memory and binlog-disk figures of the stats command (memstat.c, job_bytes in job.c).
// The server-level checks (what "stats" prints) are in testserv.c.

#define SEC ((int64)1000000000)

static Tube *default_tube;

void
cttest_job_bytes_counts_jobs_not_copies()
{
    TUBE_ASSIGN(default_tube, make_tube("default"));
    uint64 before = job_bytes;

    Job *a = make_job(1, 0, 1, 10, default_tube);
    assertf(job_bytes == before + sizeof(Job) + 10, "job_bytes %" PRIu64, job_bytes);
    Job *b = make_job(1, 0, 1, 0, default_tube);
    assertf(job_bytes == before + 2 * sizeof(Job) + 10, "job_bytes %" PRIu64, job_bytes);

    // copies (peek replies) are not jobs: neither counted nor uncounted
    Job *c = job_copy(a);
    assertf(job_bytes == before + 2 * sizeof(Job) + 10, "a copy changed job_bytes to %" PRIu64, job_bytes);
    job_free(c);
    assertf(job_bytes == before + 2 * sizeof(Job) + 10, "freeing a copy changed job_bytes to %" PRIu64, job_bytes);

    job_free(a);
    job_free(b);
    assertf(job_bytes == before, "job_bytes %" PRIu64 " after freeing, want %" PRIu64, job_bytes, before);
}

void
cttest_memstat_tick_reads_only_when_due()
{
    memset(&memstat, 0, sizeof memstat);
    memstat_interval = 10 * SEC;
    int64 t0 = 1000 * SEC;

    int64 d = memstat_tick(t0, NULL);
    assertf(memstat.checked_at == t0, "the first tick reads");
    assertf(d == 10 * SEC, "next reading due in %" PRId64 " ns", d);

    d = memstat_tick(t0 + 4 * SEC, NULL);
    assertf(memstat.checked_at == t0, "not due yet: no reading");
    assertf(d == 6 * SEC, "next reading due in %" PRId64 " ns", d);

    d = memstat_tick(t0 + 10 * SEC, NULL);
    assertf(memstat.checked_at == t0 + 10 * SEC, "due: read again");
    assertf(d == 10 * SEC, "next reading due in %" PRId64 " ns", d);

    memstat_tick(t0, NULL);
    assertf(memstat.checked_at == t0, "the clock went back: read again");
}

void
cttest_memstat_off()
{
    memset(&memstat, 0, sizeof memstat);
    memstat_interval = 0;
    assert(memstat_tick(12345 * SEC, NULL) == 0);
    assertf(memstat.checked_at == 0, "-i0: never read");
}

void
cttest_memstat_read()
{
    Memstat m;
    memset(&m, 0, sizeof m);
    memstat_read(&m, ctdir());
    assertf(m.disk_total > 0, "disk_total %" PRIu64, m.disk_total);
    assertf(m.disk_free <= m.disk_total, "disk_free %" PRIu64 " > total %" PRIu64, m.disk_free, m.disk_total);
#ifdef __linux__
    assertf(m.rss > 0, "rss %" PRIu64, m.rss);
    assertf(m.rss_peak >= m.rss, "peak %" PRIu64 " < rss %" PRIu64, m.rss_peak, m.rss);
    assertf(m.system_total > m.rss, "system_total %" PRIu64, m.system_total);
    assertf(m.system_available > 0 && m.system_available <= m.system_total,
            "available %" PRIu64 " of %" PRIu64, m.system_available, m.system_total);
#endif

    memstat_read(&m, NULL);
    assertf(m.disk_total == 0 && m.disk_free == 0, "no binlog directory: no disk figures");
}

// What one reading costs. It runs from prottick at most once every -i seconds (default 60), never per command.
void
ctbench_memstat_read(int n)
{
    Memstat m;
    char *dir = ctdir();
    int i;
    for (i = 0; i < n; i++) {
        memstat_read(&m, dir);
    }
}
