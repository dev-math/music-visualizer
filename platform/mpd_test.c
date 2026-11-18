#include "platform/mpd.h"
#include "tests/check.h"

#include <string.h>

// Real replies, captured from mpd 0.24 by sending `status` and `currentsong`
// as one command list. Keys we do not know about are in here on purpose:
// they have to be ignored, not refused.
static const char *const PLAYING_RESPONSE =
    "volume: 100\n"
    "repeat: 0\n"
    "random: 1\n"
    "state: play\n"
    "song: 0\n"
    "time: 36:178\n"
    "elapsed: 35.666\n"
    "bitrate: 128\n"
    "duration: 177.609\n"
    "audio: 44100:f:2\n"
    "file: Manu Chao - Singles/Manu Chao - Lagrimas de oro.m4a\n"
    "Artist: Manu Chao\n"
    "Title: Lagrimas de oro\n"
    "duration: 177.609\n"
    "Pos: 0\n"
    "Id: 1\n"
    "OK\n";

static const char *const PAUSED_RESPONSE = "state: pause\n"
                                           "elapsed: 12.250\n"
                                           "duration: 177.609\n"
                                           "file: Album/02 - Track.mp3\n"
                                           "OK\n";

// Nothing is playing, so mpd sends no song at all and no elapsed time.
static const char *const STOPPED_RESPONSE = "volume: 100\n"
                                            "state: stop\n"
                                            "playlistlength: 9\n"
                                            "OK\n";

static int should_read_a_playing_song(void) {
    MpdStatus status;
    CHECK_AND_FAIL(Mpd_ParseStatus(PLAYING_RESPONSE, &status));

    CHECK(status.state == MPD_PLAYING);
    CHECK(fabs(status.elapsed - 35.666) < 1e-6);
    CHECK(fabs(status.duration - 177.609) < 1e-6);
    CHECK(strcmp(status.file,
                 "Manu Chao - Singles/Manu Chao - Lagrimas de oro.m4a") == 0);
    return CHECK_RESULT();
}

static int should_read_a_paused_song(void) {
    MpdStatus status;
    CHECK_AND_FAIL(Mpd_ParseStatus(PAUSED_RESPONSE, &status));

    CHECK(status.state == MPD_PAUSED);
    CHECK(fabs(status.elapsed - 12.25) < 1e-6);
    CHECK(strcmp(status.file, "Album/02 - Track.mp3") == 0);
    return CHECK_RESULT();
}

// Stopped is a valid answer, not a failure: there is simply no song.
static int should_read_a_stopped_player(void) {
    MpdStatus status;
    CHECK_AND_FAIL(Mpd_ParseStatus(STOPPED_RESPONSE, &status));

    CHECK(status.state == MPD_STOPPED);
    CHECK(status.file[0] == '\0');
    CHECK(status.elapsed == 0.0);
    return CHECK_RESULT();
}

typedef struct {
    const char *name;
    const char *response;
} RejectedCase;

static int should_reject(const RejectedCase *c) {
    MpdStatus status;
    CHECK(!Mpd_ParseStatus(c->response, &status));
    return CHECK_RESULT();
}

// A path we cannot hold is refused rather than truncated: a truncated path
// would name a different file, or none, and we would decode the wrong thing.
static int should_reject_a_path_that_does_not_fit(void) {
    char response[MPD_PATH_MAX + 64];
    int written = snprintf(response, sizeof response, "state: play\nfile: ");
    CHECK_AND_FAIL(written > 0);

    memset(response + written, 'a', MPD_PATH_MAX);
    snprintf(response + written + MPD_PATH_MAX,
             sizeof response - written - MPD_PATH_MAX, "\nOK\n");

    MpdStatus status;
    CHECK(!Mpd_ParseStatus(response, &status));
    return CHECK_RESULT();
}

// Nobody is listening on this port, so connecting must report the failure
// instead of handing back something that looks usable.
static int should_report_a_refused_connection(void) {
    Mpd *mpd = Mpd_Connect("127.0.0.1", 1);
    CHECK(mpd == NULL);
    Mpd_Close(mpd);
    return CHECK_RESULT();
}

// --- cover art --------------------------------------------------------

// Real headers, captured from mpd 0.24 with `readpicture <uri> 0`. The PNG is
// larger than one chunk and the JPEG arrives whole, which are the two cases
// the chunk loop has to tell apart.
static const char *const PART_OF_A_PICTURE = "size: 754761\n"
                                             "type: image/png\n"
                                             "binary: 8192\n";

static const char *const A_WHOLE_PICTURE = "size: 108741\n"
                                           "type: image/jpeg\n"
                                           "binary: 108741\n";

static int should_read_a_header_bigger_than_one_chunk(void) {
    MpdPictureHeader header;
    CHECK_AND_FAIL(Mpd_ParsePictureHeader(PART_OF_A_PICTURE, &header));

    CHECK(header.total == 754761u);
    CHECK(header.chunk == 8192u);
    return CHECK_RESULT();
}

static int should_read_a_header_that_holds_the_whole_picture(void) {
    MpdPictureHeader header;
    CHECK_AND_FAIL(Mpd_ParsePictureHeader(A_WHOLE_PICTURE, &header));

    CHECK(header.total == 108741u);
    CHECK(header.chunk == header.total);
    return CHECK_RESULT();
}

// A song with no picture answers with the bare terminator. That is the
// ordinary case for most files and must read as "none", not as a failure, or
// every coverless track would log an error four times a second.
static int should_read_a_song_with_no_picture(void) {
    MpdPictureHeader header = {.total = 1, .chunk = 1};
    CHECK_AND_FAIL(Mpd_ParsePictureHeader("OK\n", &header));

    CHECK(header.total == 0u);
    CHECK(header.chunk == 0u);
    return CHECK_RESULT();
}

static int should_reject_a_picture_header(const RejectedCase *c) {
    MpdPictureHeader header;
    CHECK(!Mpd_ParsePictureHeader(c->response, &header));
    return CHECK_RESULT();
}

int main(void) {
    CHECK_RUN(should_read_a_playing_song);
    CHECK_RUN(should_read_a_paused_song);
    CHECK_RUN(should_read_a_stopped_player);

    static const RejectedCase rejected[] = {
        {.name = "an error from the server",
         .response = "ACK [50@0] {play} No such song\n"},
        {.name = "no state at all", .response = "volume: 100\nOK\n"},
        {.name = "a state it does not know",
         .response = "state: dancing\nOK\n"},
        {.name = "elapsed that is not a number",
         .response = "state: play\nelapsed: soon\nOK\n"},
        {.name = "a reply that stops mid-air",
         .response = "state: play\nelapsed: 1.0\n"},
        {.name = "a line with no colon", .response = "state: play\nwhat\nOK\n"},
        {.name = "nothing", .response = ""},
    };
    CHECK_EACH_CASE(rejected, should_reject);

    CHECK_RUN(should_reject_a_path_that_does_not_fit);
    CHECK_RUN(should_report_a_refused_connection);

    CHECK_RUN(should_read_a_header_bigger_than_one_chunk);
    CHECK_RUN(should_read_a_header_that_holds_the_whole_picture);
    CHECK_RUN(should_read_a_song_with_no_picture);

    static const RejectedCase badHeaders[] = {
        {.name = "a server that refuses the command",
         .response = "ACK [5@0] {} unknown command \"readpicture\"\n"},
        {.name = "a song mpd does not have",
         .response = "ACK [50@0] {readpicture} No such song\n"},
        {.name = "a chunk with no size to fit it into",
         .response = "type: image/png\nbinary: 8192\n"},
        {.name = "a chunk bigger than the whole picture",
         .response = "size: 100\nbinary: 101\n"},
        // Nothing arriving is the one that would hang rather than fail: the
        // chunk loop keeps asking from the same offset for ever.
        {.name = "a chunk of nothing", .response = "size: 100\nbinary: 0\n"},
        {.name = "a size that is not a number",
         .response = "size: lots\nbinary: 4\n"},
        {.name = "a size that would not fit in memory",
         .response = "size: 99999999999\nbinary: 8192\n"},
        {.name = "a negative size", .response = "size: -4\nbinary: 4\n"},
        {.name = "a reply that stops before its bytes",
         .response = "size: 100\ntype: image/png\n"},
        {.name = "nothing", .response = ""},
    };
    CHECK_EACH_CASE(badHeaders, should_reject_a_picture_header);
    return CHECK_RESULT();
}
