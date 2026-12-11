#define _POSIX_C_SOURCE 200809L

#include "monitor/monitor_timer.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

struct timespec add_timer_period(struct timespec time,
                                 long milliseconds) {
    time.tv_sec += milliseconds / 1000;
    time.tv_nsec += (milliseconds % 1000) * 1000000L;
    if (time.tv_nsec >= 1000000000L) {
        ++time.tv_sec;
        time.tv_nsec -= 1000000000L;
    }
    return time;
}

static bool wait_until(const struct timespec* deadline) {
    int result;
    do {
        result = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, deadline, NULL);
    } while (result == EINTR);

    if (result != 0) {
        fprintf(stderr, "Could not wait for the timer: %s\n", strerror(result));
        return false;
    }
    return true;
}

bool run_period_probe(long period_ms) {
    const int sample_count = 3;
    const long simulated_work_ms = 200;
    struct timespec start;
    if (clock_gettime(CLOCK_MONOTONIC, &start) == -1) {
        perror("Could not read the monotonic clock");
        return false;
    }

    struct timespec deadline = start;
    for (int index = 0; index < sample_count; ++index) {
        if (!wait_until(&deadline))
            return false;

        struct timespec actual;
        if (clock_gettime(CLOCK_MONOTONIC, &actual) == -1) {
            perror("Could not read the monotonic clock");
            return false;
        }
        intmax_t elapsed_ms =
            ((intmax_t)actual.tv_sec - (intmax_t)start.tv_sec) * 1000 + (actual.tv_nsec - start.tv_nsec) / 1000000L;
        if (printf("%jd\n", elapsed_ms) < 0 || fflush(stdout) == EOF) {
            perror("Could not write the sample start time");
            return false;
        }

        struct timespec work_end = add_timer_period(actual, simulated_work_ms);
        if (!wait_until(&work_end))
            return false;

        deadline = add_timer_period(deadline, period_ms);
    }
    return true;
}
