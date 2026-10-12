#include "check.h"

static int should_add_one_and_one(void) {
    CHECK(1 + 1 == 2);
    return CHECK_RESULT();
}

int main(void) {
    CHECK_RUN(should_add_one_and_one);
    return CHECK_RESULT();
}
