// SPDX-License-Identifier: 0BSD
//
// Scene timing over timer.device's ReadEClock(): see timer.c.

#ifndef P96CTS_TIMER_H
#define P96CTS_TIMER_H

#include <devices/timer.h>
#include <stdbool.h>

// Where a run's time goes, in microseconds, summed over its testcases.
struct Times {
    ULONG render_us; // the scenes, up to the end of WaitBlit()
    ULONG setup_us;  // the walls and the poisoned scene before each one
    ULONG load_us;   // reading the golden PNGs
    ULONG save_us;   // writing captured and failure PNGs
};

void times_add(struct Times *to, const struct Times *from);

bool timer_open(void);
void timer_close(void);

void timer_now(struct EClockVal *now);
ULONG eclock_micros(const struct EClockVal *t0, const struct EClockVal *t1);
ULONG eclock_millis(const struct EClockVal *t0, const struct EClockVal *t1);

#endif
