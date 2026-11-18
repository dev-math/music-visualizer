#include "app/follow.h"
#include "core/features.h"
#include "platform/mpd.h"
#include "tests/check.h"

#include <string.h>

typedef struct {
    const char *name;
    const char *library;
    const char *file;
    const char *expected; // NULL when the join must be refused
} PathCase;

static int should_join_a_library_path(const PathCase *c) {
    char joined[64];
    bool resolved =
        Follow_ResolvePath(c->library, c->file, joined, sizeof joined);

    CHECK_AND_FAIL(resolved == (c->expected != NULL));
    if (c->expected != NULL)
        CHECK(strcmp(joined, c->expected) == 0);
    else
        CHECK(joined[0] == '\0');
    return CHECK_RESULT();
}

// Nobody is listening on port 1, which is the normal case of MPD not running
// yet: the show has to go on, idling, and keep its own time.
static int should_idle_without_a_server(void) {
    Follow *follow = Follow_Create("127.0.0.1", 1, "/nowhere");
    CHECK_AND_FAIL(follow != NULL);

    FrameSource source = Follow_Source(follow);
    CHECK_AND_FAIL(source.Next != NULL);

    for (int frame = 0; frame < 3; frame++) {
        FrameParams params = {0};
        CHECK_AND_FAIL(source.Next(source.state, &params));
        CHECK(params.seconds >= 0.0f);

        // The idle animation is a known function of time, so this says
        // "nothing was measured" rather than merely "something came back".
        AudioFeatures idle = Features_Idle(params.seconds);
        CHECK(params.audio.bass == idle.bass);
        CHECK(params.audio.mid == idle.mid);
        CHECK(params.audio.treble == idle.treble);
    }

    Follow_Destroy(follow);
    return CHECK_RESULT();
}

static int should_survive_a_destroy_of_nothing(void) {
    Follow_Destroy(NULL);
    CHECK(true);
    return CHECK_RESULT();
}

int main(void) {
    static const PathCase paths[] = {
        {.name = "a song in an album folder",
         .library = "/music",
         .file = "Album/01 - Song.m4a",
         .expected = "/music/Album/01 - Song.m4a"},
        {.name = "a library path that already ends in a slash",
         .library = "/music/",
         .file = "Song.mp3",
         .expected = "/music//Song.mp3"},
        {.name = "a relative library path",
         .library = ".",
         .file = "Song.mp3",
         .expected = "./Song.mp3"},
        {.name = "longer than the buffer",
         .library = "/music",
         .file = "a path so deep that joining it to the library overruns the "
                 "buffer this test gave",
         .expected = NULL},
    };
    CHECK_EACH_CASE(paths, should_join_a_library_path);

    CHECK_RUN(should_idle_without_a_server);
    CHECK_RUN(should_survive_a_destroy_of_nothing);
    return CHECK_RESULT();
}
