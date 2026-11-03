#ifndef CHECK_H
#define CHECK_H

#include <math.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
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
 * Single tests: an `int test(void)` function run through CHECK_RUN(test).
 * Each test or case prints `=== RUN name [case]`, its failures indented
 * with file:line, then `--- PASS` or `--- FAIL`; the binary ends with a
 * passed/failed count. CHECK_CASE_FAILED() tells whether the running test
 * or case has failed so far (e.g. to name a debug dump).
 *
 * Death tests: CHECK_ABORTS(stmt) runs stmt in a forked child (stderr
 * silenced) and passes only if the child dies from SIGABRT, e.g. a failed
 * assert(). Needs POSIX (the Makefile builds tests with _POSIX_C_SOURCE).
 *
 *   CHECK_ABORTS(Framebuffer_PutPixel(fb, (Pixel){-1, 0}, color));
 */

static int check_failures = 0;
static int check_tests_run = 0;
static int check_tests_failed = 0;
static const char *check_test_name = NULL;
static const char *check_case_name = NULL;
static int check_case_failures_at_start = 0;

/* Everything goes to stderr (unbuffered) so failures and status lines stay in
 * order. Colors only when stderr is a terminal. */
static inline const char *check_color(const char *code) {
    return isatty(STDERR_FILENO) ? code : "";
}
#define CHECK_GREEN check_color("\033[32m")
#define CHECK_RED check_color("\033[31m")
#define CHECK_RESET check_color("\033[0m")

static inline void check_print_label(void) {
    fprintf(stderr, "%s", check_test_name);
    if (check_case_name != NULL)
        fprintf(stderr, " [%s]", check_case_name);
    fprintf(stderr, "\n");
}

static inline void check_print_summary(void) {
    int passed = check_tests_run - check_tests_failed;
    fprintf(stderr, "%s%d passed%s, %s%d failed%s\n",
            passed > 0 ? CHECK_GREEN : "", passed, CHECK_RESET,
            check_tests_failed > 0 ? CHECK_RED : "", check_tests_failed,
            CHECK_RESET);
}

/* Opens a test (or one case of a table test); returns the failure count so
 * check_end can tell whether this test added any. The first call registers
 * the summary to print when the binary exits (forked death-test children
 * leave with _exit and skip it). */
static inline int check_begin(const char *test, const char *case_name) {
    static int summary_registered = 0;
    if (!summary_registered) {
        atexit(check_print_summary);
        summary_registered = 1;
    }
    check_test_name = test;
    check_case_name = case_name;
    check_case_failures_at_start = check_failures;
    fprintf(stderr, "=== RUN  ");
    check_print_label();
    return check_failures;
}

static inline void check_end(int failures_before) {
    int failed = check_failures > failures_before;
    check_tests_run++;
    check_tests_failed += failed;
    fprintf(stderr, "%s--- %s%s ", failed ? CHECK_RED : CHECK_GREEN,
            failed ? "FAIL" : "PASS", CHECK_RESET);
    check_print_label();
    check_test_name = NULL;
    check_case_name = NULL;
}

static inline void check_record_failure(const char *macro, const char *file,
                                        int line, const char *expr) {
    fprintf(stderr, "    %s:%d: %s failed: %s\n", file, line, macro, expr);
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
            int check_before = check_begin(#run, (cases)[check_i].name);       \
            (void)run(&(cases)[check_i]);                                      \
            check_end(check_before);                                           \
        }                                                                      \
    } while (0)

#define CHECK_RUN(test)                                                        \
    do {                                                                       \
        int check_before = check_begin(#test, NULL);                           \
        (void)test();                                                          \
        check_end(check_before);                                               \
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

#define CHECK_CASE_FAILED() (check_failures > check_case_failures_at_start)

#define CHECK_RESULT() (check_failures == 0 ? 0 : 1)

#endif
