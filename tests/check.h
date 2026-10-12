#ifndef CHECK_H
#define CHECK_H

#include <math.h>
#include <stdio.h>

/* Minimal test harness: each tests/test_*.c is its own binary and must end
 * main() with `return CHECK_RESULT();`.
 *
 *   CHECK(x > 0);
 *   return CHECK_RESULT();
 */

static int check_failures = 0;

#define CHECK(cond)                                                            \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__,   \
                    #cond);                                                    \
            check_failures++;                                                  \
        }                                                                      \
    } while (0)

#define CHECK_RESULT() (check_failures == 0 ? 0 : 1)

#endif
