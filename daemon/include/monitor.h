#ifndef MONITOR_H
#define MONITOR_H

#include <stdbool.h>

bool run_monitor(long pid,
                 const char* history_directory,
                 long period_ms,
                 long max_snapshots);

#endif
