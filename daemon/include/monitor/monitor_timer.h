#ifndef MONITOR_TIMER_H
#define MONITOR_TIMER_H

#include <stdbool.h>
#include <time.h>

struct timespec add_timer_period(struct timespec time,
                                 long milliseconds);

bool run_period_probe(long period_ms);

#endif
