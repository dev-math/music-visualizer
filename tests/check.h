#ifndef CHECK_H
#define CHECK_H

#include <math.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

/* Minimal test harness: each *_test.c is its own binary and must end
 * main() with `return CHECK_RESULT();`. CHECK records a failure and keeps
 * going. CHECK_AND_FAIL records it the same way, then returns the failing
 * result from the current function, so it stops a loop at the first bad item
 * and guards later checks (e.g. against a NULL). The function must return int.
 * It skips the rest of the function, cleanup included: put early-exit checks
 * in a helper and free resources in the caller, or the leak check fails.
 *
 *   CHECK_AND_FAIL(buf != NULL);
 *   for (int i = 0; i < n; i++)
 *       CHECK_AND_FAIL(buf[i] == 0);
 *   return CHECK_RESULT();
 *
 * Table-driven tests (Go style): an array of case structs with a `name`
 * field, run through one `int run(const Case *)` function. Failures are
 * tagged with the case name, and CHECK_AND_FAIL only ends that case.
 *
 *   static const SizeCase cases[] = {{"zero width", 0, 768}, ...};
 *   CHECK_EACH_CASE(cases, should_reject_size);
 *
 * Death tests: CHECK_ABORTS(stmt) runs stmt in a forked child (stderr
 * silenced) and passes only if the child dies from SIGABRT, e.g. a failed
 * assert(). Needs POSIX (the Makefile builds tests with _POSIX_C_SOURCE).
 *
 *   CHECK_ABORTS(framebuffer_put_pixel(fb, -1, 0, color));
 */

static int check_failures = 0;
static const char *check_case_name = NULL;

static inline void check_record_failure(const char *macro, const char *file,
                                        int line, const char *expr) {
    if (check_case_name != NULL)
        fprintf(stderr, "%s:%d: [%s] %s failed: %s\n", file, line,
                check_case_name, macro, expr);
    else
        fprintf(stderr, "%s:%d: %s failed: %s\n", file, line, macro, expr);
    check_failures++;
}

#define CHECK(cond)                                                            \
    do {                                                                       \
        if (!(cond))                                                           \
            check_record_failure("CHECK", __FILE__, __LINE__, #cond);          \
    } while (0)

#define CHECK_AND_FAIL(cond)                                                   \
    do {                                                                       \
        if (!(cond)) {                                                         \
            check_record_failure("CHECK_AND_FAIL", __FILE__, __LINE__, #cond); \
            return CHECK_RESULT();                                             \
        }                                                                      \
    } while (0)

#define CHECK_EACH_CASE(cases, run)                                            \
    do {                                                                       \
        for (size_t check_i = 0; check_i < sizeof(cases) / sizeof((cases)[0]); \
             check_i++) {                                                      \
            check_case_name = (cases)[check_i].name;                           \
            (void)run(&(cases)[check_i]);                                      \
        }                                                                      \
        check_case_name = NULL;                                                \
    } while (0)

#define CHECK_ABORTS(stmt)                                                     \
    do {                                                                       \
        fflush(NULL);                                                          \
        pid_t check_pid = fork();                                              \
        if (check_pid == 0) {                                                  \
            if (freopen("/dev/null", "w", stderr) == NULL)                     \
                _exit(2);                                                      \
            stmt;                                                              \
            _exit(0);                                                          \
        }                                                                      \
        int check_status = 0;                                                  \
        if (check_pid < 0 || waitpid(check_pid, &check_status, 0) < 0 ||       \
            !WIFSIGNALED(check_status) || WTERMSIG(check_status) != SIGABRT)   \
            check_record_failure("CHECK_ABORTS", __FILE__, __LINE__, #stmt);   \
    } while (0)

#define CHECK_RESULT() (check_failures == 0 ? 0 : 1)

#endif
