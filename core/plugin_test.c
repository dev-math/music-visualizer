#include "core/plugin.h"
#include "draw/framebuffer.h"
#include "tests/check.h"
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 16, HEIGHT = 8, MAX_EVENTS = 16 };

// A named fake standing in for a real effect. Every instance records what it
// was asked to do into one shared log, so a test can assert the order the
// chain called things in and that nothing was created without being
// destroyed. One fake, configured per instance, rather than a stub per test.
typedef struct {
    char created[MAX_EVENTS];
    char rendered[MAX_EVENTS];
    char destroyed[MAX_EVENTS];
    int createdCount;
    int renderedCount;
    int destroyedCount;
    int createdWidth;
    int createdHeight;
} FakeLog;

static FakeLog fakeLog;

typedef struct {
    char tag;
} FakeState;

// The tag each fake writes into the log. Set before the chain is created,
// because Create takes only the frame size. fakeFailAtCall makes the nth
// Create fail (0 = never), which is how the half-built chain is tested.
static char fakeTag = 'a';
static int fakeFailAtCall = 0;
static int fakeCreateCalls = 0;

static void *fake_create(int width, int height) {
    if (++fakeCreateCalls == fakeFailAtCall)
        return NULL;
    FakeState *state = malloc(sizeof *state);
    if (state == NULL)
        return NULL;
    state->tag = fakeTag;
    fakeLog.createdWidth = width;
    fakeLog.createdHeight = height;
    fakeLog.created[fakeLog.createdCount++] = fakeTag;
    fakeTag++;
    return state;
}

static void fake_render(void *state, Framebuffer *fb,
                        const FrameContext *frame) {
    FakeState *fake = state;
    fakeLog.rendered[fakeLog.renderedCount++] = fake->tag;
    // Writing proves the plugin was handed a usable frame, and lets a later
    // plugin see what an earlier one did.
    Framebuffer_PutPixel(fb, (Pixel){fakeLog.renderedCount - 1, 0},
                         (Color)frame->params.seconds);
}

static void fake_destroy(void *state) {
    FakeState *fake = state;
    fakeLog.destroyed[fakeLog.destroyedCount++] = fake->tag;
    free(state);
}

static const Plugin FAKE = {.name = "fake",
                            .Create = fake_create,
                            .Render = fake_render,
                            .Destroy = fake_destroy};

// A plugin that keeps no state at all: Create and Destroy stay NULL, which
// the chain has to tolerate.
static int statelessRenders = 0;

static void stateless_render(void *state, Framebuffer *fb,
                             const FrameContext *frame) {
    (void)state, (void)fb, (void)frame;
    statelessRenders++;
}

static const Plugin STATELESS = {.name = "stateless",
                                 .Render = stateless_render};

static void reset_fakes(void) {
    memset(&fakeLog, 0, sizeof fakeLog);
    fakeTag = 'a';
    fakeFailAtCall = 0;
    fakeCreateCalls = 0;
    statelessRenders = 0;
}

static int should_create_one_state_per_plugin(void) {
    reset_fakes();
    static const Plugin *const plugins[] = {&FAKE, &FAKE, &FAKE};

    PluginChain *chain = PluginChain_Create(plugins, 3, WIDTH, HEIGHT);
    CHECK_AND_FAIL(chain != NULL);
    CHECK(fakeLog.createdCount == 3);
    CHECK(memcmp(fakeLog.created, "abc", 3) == 0);
    CHECK(fakeLog.createdWidth == WIDTH);
    CHECK(fakeLog.createdHeight == HEIGHT);

    PluginChain_Destroy(chain);
    return CHECK_RESULT();
}

// The order is the contract: a scene author reads the list top to bottom and
// that is the order the frame passes through.
static int should_render_in_order(void) {
    reset_fakes();
    static const Plugin *const plugins[] = {&FAKE, &FAKE, &FAKE};
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    PluginChain *chain = PluginChain_Create(plugins, 3, WIDTH, HEIGHT);
    CHECK_AND_FAIL(chain != NULL);
    FrameContext frame = {.params = {.seconds = 1.0f}, .previous = NULL};

    PluginChain_Render(chain, fb, &frame);
    CHECK(fakeLog.renderedCount == 3);
    CHECK(memcmp(fakeLog.rendered, "abc", 3) == 0);

    PluginChain_Render(chain, fb, &frame);
    CHECK(fakeLog.renderedCount == 6);
    CHECK(memcmp(fakeLog.rendered, "abcabc", 6) == 0);

    PluginChain_Destroy(chain);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Every state that was created must be destroyed, or the sanitiser build
// turns a leak here into a failure everywhere.
static int should_destroy_every_state(void) {
    reset_fakes();
    static const Plugin *const plugins[] = {&FAKE, &FAKE};

    PluginChain *chain = PluginChain_Create(plugins, 2, WIDTH, HEIGHT);
    CHECK_AND_FAIL(chain != NULL);
    PluginChain_Destroy(chain);

    CHECK(fakeLog.destroyedCount == 2);
    CHECK(memcmp(fakeLog.destroyed, "ab", 2) == 0);
    return CHECK_RESULT();
}

// A failed Create must not leave a half-built chain behind: the states
// already made are destroyed and the caller gets NULL, so a startup failure
// cannot leak.
static int should_fail_cleanly_when_create_fails(void) {
    reset_fakes();
    static const Plugin *const plugins[] = {&FAKE, &FAKE, &FAKE};
    fakeFailAtCall = 3;

    PluginChain *chain = PluginChain_Create(plugins, 3, WIDTH, HEIGHT);
    CHECK(chain == NULL);
    CHECK(fakeLog.createdCount == 2);
    CHECK(fakeLog.destroyedCount == 2);
    CHECK(memcmp(fakeLog.destroyed, "ab", 2) == 0);
    return CHECK_RESULT();
}

// Plugins without state are ordinary members of the chain.
static int should_accept_a_plugin_without_state(void) {
    reset_fakes();
    static const Plugin *const plugins[] = {&STATELESS, &FAKE, &STATELESS};
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    PluginChain *chain = PluginChain_Create(plugins, 3, WIDTH, HEIGHT);
    CHECK_AND_FAIL(chain != NULL);
    FrameContext frame = {.params = {0}, .previous = NULL};
    PluginChain_Render(chain, fb, &frame);

    CHECK(statelessRenders == 2);
    CHECK(fakeLog.renderedCount == 1);

    PluginChain_Destroy(chain);
    CHECK(fakeLog.destroyedCount == 1);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

static int should_render_nothing_for_an_empty_chain(void) {
    reset_fakes();
    static const Plugin *const plugins[] = {&FAKE};
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    PluginChain *chain = PluginChain_Create(plugins, 0, WIDTH, HEIGHT);
    CHECK_AND_FAIL(chain != NULL);
    FrameContext frame = {.params = {0}, .previous = NULL};
    PluginChain_Render(chain, fb, &frame);
    CHECK(fakeLog.renderedCount == 0);

    PluginChain_Destroy(chain);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Destroying nothing is allowed, so a failed startup can clean up without
// checking first.
static int should_tolerate_destroying_null(void) {
    PluginChain_Destroy(NULL);
    CHECK(true);
    return CHECK_RESULT();
}

static int should_abort_on_a_bad_chain(void) {
    static const Plugin *const plugins[] = {&FAKE};
    CHECK_ABORTS(PluginChain_Create(plugins, -1, WIDTH, HEIGHT));
    CHECK_ABORTS(PluginChain_Create(NULL, 1, WIDTH, HEIGHT));
    return CHECK_RESULT();
}

int main(void) {
    CHECK_RUN(should_create_one_state_per_plugin);
    CHECK_RUN(should_render_in_order);
    CHECK_RUN(should_destroy_every_state);
    CHECK_RUN(should_fail_cleanly_when_create_fails);
    CHECK_RUN(should_accept_a_plugin_without_state);
    CHECK_RUN(should_render_nothing_for_an_empty_chain);
    CHECK_RUN(should_tolerate_destroying_null);
    CHECK_RUN(should_abort_on_a_bad_chain);
    return CHECK_RESULT();
}
