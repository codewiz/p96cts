// SPDX-License-Identifier: 0BSD

#include <exec/libraries.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include "report.h"
#include "timer.h"

// libnix's stdio.h declares asprintf but not vasprintf, even though
// libc.a ships it; declare it the way that header would.
extern __stdargs int vasprintf(char **__restrict strp,
                               const char *__restrict fmt, va_list ap);

// The REPORTFILE, when one is open.
static FILE *rpt_file;

// The single sink: one complete line, without the trailing newline --
// how a line ends is the sink's business.
void rpt(enum ReportKind kind, const char *line) {
    (void)kind; // stdout keeps every kind; future sinks split on it
    fputs(line, stdout);
    putchar('\n');
    if (rpt_file) {
        fputs(line, rpt_file);
        putc('\n', rpt_file);
        // Per line: a failing driver can take the machine with it, and a
        // report that stops at the fatal testcase is the useful one.
        fflush(rpt_file);
    }
}

// Duplicate every line into <path> alongside stdout, flushed per line so
// the report survives a run that takes the machine down. rpt_close() is
// safe without a matching rpt_open().
bool rpt_open(const char *path) {
    rpt_close();
    rpt_file = fopen(path, "w");
    return rpt_file != NULL;
}

void rpt_close(void) {
    if (rpt_file) {
        fclose(rpt_file);
        rpt_file = NULL;
    }
}

// The reporter itself could not allocate: emit a fixed last-resort mark
// (a GUI sink might DisplayBeep() instead).
void rpt_panic(void) {
    // Static text on purpose: this runs when malloc has already failed.
    fputs("*** OUT OF MEMORY ***\n", stdout);
}

static void vrptf(enum ReportKind kind, const char *fmt, va_list ap) {
    char *buf = NULL;

    if (vasprintf(&buf, fmt, ap) < 0) {
        rpt_panic();
        return;
    }
    rpt(kind, buf);
    free(buf);
}

// printf one whole line into rpt(); rpt_errorf() the same, tagged RPT_ERROR.
void rptf(const char *fmt, ...) {
    va_list ap;

    va_start(ap, fmt);
    vrptf(RPT_INFO, fmt, ap);
    va_end(ap);
}

// One report-header line, "name version.revision", the name taken from
// the library node itself. Silent when the library is not around, so
// optional libraries need no test at the call.
void rpt_libver(struct Library *lib) {
    if (lib)
        rptf("%s %u.%u", (const char *)lib->lib_Node.ln_Name,
             (unsigned)lib->lib_Version, (unsigned)lib->lib_Revision);
}

void rpt_errorf(const char *fmt, ...) {
    va_list ap;

    va_start(ap, fmt);
    vrptf(RPT_ERROR, fmt, ap);
    va_end(ap);
}

// One testcase's verdict line: "PASS <time> <name>", or
// "FAIL <time> <name> <reason>" with the reason formatted printf-style.
// `micros` is how long the scene took to render.
void rpt_success(const char *name, ULONG micros) {
    char *buf = NULL;

    if (asprintf(&buf, "PASS %4lu.%03lums %s",
                 (unsigned long)(micros / 1000),
                 (unsigned long)(micros % 1000), name) < 0) {
        rpt_panic();
        return;
    }
    rpt(RPT_PASS, buf);
    free(buf);
}

void rpt_failure(const char *name, ULONG micros, const char *fmt, ...) {
    char *reason = NULL, *buf = NULL;
    va_list ap;
    int r;

    va_start(ap, fmt);
    r = vasprintf(&reason, fmt, ap);
    va_end(ap);
    if (r < 0 || asprintf(&buf, "FAIL %4lu.%03lums %-24s %s",
                          (unsigned long)(micros / 1000),
                          (unsigned long)(micros % 1000), name, reason) < 0) {
        rpt_panic();
        free(reason);
        return;
    }
    rpt(RPT_FAIL, buf);
    free(reason);
    free(buf);
}

// "skip <name> <why>" for a testcase the run does not apply to. The time
// column is left blank so the names align with the PASS/FAIL lines.
void rpt_skip(const char *name, const char *why) {
    char *buf = NULL;

    if (asprintf(&buf, "skip %10s %-24s %s", "", name, why) < 0) {
        rpt_panic();
        return;
    }
    rpt(RPT_SKIP, buf);
    free(buf);
}

// Print "<what> at $<first>-$<last>", the first and last byte of it, and their
// VRAM offsets when base, the start of the board's VRAM, is known (not 0).
void rpt_addr(const char *what, ULONG first, ULONG last, ULONG base) {
    if (base)
        rptf("%s at $%08lX-$%08lX, VRAM offset $%06lX-$%06lX", what, (unsigned long)first,
             (unsigned long)last, (unsigned long)(first - base), (unsigned long)(last - base));
    else
        rptf("%s at $%08lX-$%08lX", what, (unsigned long)first, (unsigned long)last);
}

// Print the bitplane pointers of a native screen.
void rpt_planes(PLANEPTR const *planes, int depth) {
    char line[sizeof "screen bitplanes at" + 8 * 10];
    int n = snprintf(line, sizeof line, "screen bitplanes at");

    for (int i = 0; i < depth && i < 8; i++)
        n += snprintf(line + n, sizeof line - n, " $%08lX", (unsigned long)planes[i]);
    rpt(RPT_INFO, line);
}

// Print "<what> <ms> rendering, <ms> scene setup, <ms> loading PNGs, <ms> saving
// PNGs, <s> elapsed": the sum of the PASS/FAIL render times, of the walls and
// poisoned scenes laid before them, of the PNG reads and writes (left out when
// nothing was written), and the wall-clock time, which also has OpenScreen(),
// readback and comparison.
void rpt_totals(const char *what, const struct Times *t, ULONG elapsed_ms) {
    char *save = NULL;

    if (t->save_us &&
        asprintf(&save, ", %lu.%03lums saving PNGs", (unsigned long)(t->save_us / 1000),
                 (unsigned long)(t->save_us % 1000)) < 0)
        save = NULL;
    rptf("%s %lu.%03lums rendering, %lu.%03lums scene setup, %lu.%03lums loading PNGs%s, "
         "%lu.%03lus elapsed",
         what, (unsigned long)(t->render_us / 1000), (unsigned long)(t->render_us % 1000),
         (unsigned long)(t->setup_us / 1000), (unsigned long)(t->setup_us % 1000),
         (unsigned long)(t->load_us / 1000), (unsigned long)(t->load_us % 1000),
         save ? save : "", (unsigned long)(elapsed_ms / 1000),
         (unsigned long)(elapsed_ms % 1000));
    free(save);
}
