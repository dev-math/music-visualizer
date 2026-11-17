// clock_gettime is POSIX, not C17, and the app build compiles without the
// -D_POSIX_C_SOURCE the test build passes on the command line.
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "platform/clock.h"
#include <time.h>

double Clock_Seconds(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec + now.tv_nsec / 1e9;
}
