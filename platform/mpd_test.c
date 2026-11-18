#include "platform/mpd.h"
#include "tests/check.h"

#include <netinet/in.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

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

// --- a fake mpd, so the socket half is tested too ---------------------
//
// Everything above parses text that was already in hand. Reading a picture is
// the other half: a header, then a counted run of bytes, then the next
// request, several times over. None of that can be reached without something
// on the other end of a socket, so here is just enough of a server -- a child
// process answering on a loopback port the kernel chose.

enum { FAKE_PICTURE_SIZE = 300, FAKE_CHUNK = 128 };

// The picture the fake serves. The run of bytes spelling "\nOK\n" in the
// middle of it is the whole point: that is a reply terminator, and a reader
// that scanned for one instead of counting the bytes the header promised
// would stop there and return a fifth of the picture.
static void fill_fake_picture(uint8_t *out) {
    for (int at = 0; at < FAKE_PICTURE_SIZE; at++)
        out[at] = (uint8_t)(at * 7 + 1);
    memcpy(out + FAKE_PICTURE_SIZE / 2, "\nOK\n", 4);
}

static bool fake_line(int socketHandle, char *out, size_t size) {
    size_t filled = 0;
    while (filled + 1 < size) {
        char byte = 0;
        if (recv(socketHandle, &byte, 1, 0) != 1)
            return false;
        if (byte == '\n') {
            out[filled] = '\0';
            return true;
        }
        out[filled++] = byte;
    }
    return false;
}

static void fake_serve_chunk(int socketHandle, const uint8_t *picture,
                             const char *request) {
    const char *space = strrchr(request, ' ');
    long at = space != NULL ? strtol(space + 1, NULL, 10) : 0;
    long left = FAKE_PICTURE_SIZE - at;
    if (at < 0 || left <= 0) {
        send(socketHandle, "ACK [50@0] {readpicture} No such song\n", 38, 0);
        return;
    }

    long chunk = left < FAKE_CHUNK ? left : FAKE_CHUNK;
    char header[64];
    int written = snprintf(header, sizeof header,
                           "size: %d\ntype: image/jpeg\nbinary: %ld\n",
                           FAKE_PICTURE_SIZE, chunk);
    send(socketHandle, header, (size_t)written, 0);
    send(socketHandle, picture + at, (size_t)chunk, 0);
    send(socketHandle, "\nOK\n", 4, 0);
}

// Answers until the client hangs up. Runs in a child, so nothing it does can
// upset the test process.
static void fake_mpd(int listening) {
    int talking = accept(listening, NULL, NULL);
    if (talking < 0)
        _exit(1);

    uint8_t picture[FAKE_PICTURE_SIZE];
    fill_fake_picture(picture);
    send(talking, "OK MPD 0.24.0\n", 14, 0);

    char request[512];
    while (fake_line(talking, request, sizeof request)) {
        if (strncmp(request, "readpicture", 11) == 0)
            fake_serve_chunk(talking, picture, request);
        else if (strncmp(request, "binarylimit", 11) == 0)
            send(talking, "OK\n", 3, 0);
        else
            send(talking, "ACK [5@0] {} unknown\n", 21, 0);
    }
    close(talking);
    _exit(0);
}

// Opens a loopback socket on whatever port is free and reports which.
static int listen_anywhere(int *outPort) {
    int listening = socket(AF_INET, SOCK_STREAM, 0);
    if (listening < 0)
        return -1;

    struct sockaddr_in wanted = {.sin_family = AF_INET,
                                 .sin_addr.s_addr = htonl(INADDR_LOOPBACK),
                                 .sin_port = 0};
    struct sockaddr_in given;
    socklen_t size = sizeof given;
    if (bind(listening, (struct sockaddr *)&wanted, sizeof wanted) < 0 ||
        listen(listening, 1) < 0 ||
        getsockname(listening, (struct sockaddr *)&given, &size) < 0) {
        close(listening);
        return -1;
    }
    *outPort = ntohs(given.sin_port);
    return listening;
}

// The picture arrives whole, in order, across as many round trips as it
// takes -- three, here, which is what makes this more than a smoke test.
static int should_read_a_picture_chunk_by_chunk(void) {
    int port = 0;
    int listening = listen_anywhere(&port);
    CHECK_AND_FAIL(listening >= 0);

    pid_t child = fork();
    CHECK_AND_FAIL(child >= 0);
    if (child == 0)
        fake_mpd(listening); // never returns
    close(listening);

    Mpd *mpd = Mpd_Connect("127.0.0.1", port);
    CHECK_AND_FAIL(mpd != NULL);

    uint8_t *bytes = NULL;
    size_t size = 0;
    MpdPicture answer = Mpd_ReadPicture(mpd, "Album/Song.mp3", &bytes, &size);
    Mpd_Close(mpd);
    waitpid(child, NULL, 0);

    CHECK_AND_FAIL(answer == MPD_PICTURE_READ);
    CHECK_AND_FAIL(bytes != NULL);
    CHECK_AND_FAIL(size == (size_t)FAKE_PICTURE_SIZE);

    uint8_t expected[FAKE_PICTURE_SIZE];
    fill_fake_picture(expected);
    CHECK(memcmp(bytes, expected, sizeof expected) == 0);

    free(bytes);
    return CHECK_RESULT();
}

// A server that hangs up mid-conversation must report a broken connection,
// not a picture and not a quiet "there is none": the caller reconnects on the
// one and gives up on the other.
static int should_report_a_connection_that_died(void) {
    int port = 0;
    int listening = listen_anywhere(&port);
    CHECK_AND_FAIL(listening >= 0);

    pid_t child = fork();
    CHECK_AND_FAIL(child >= 0);
    if (child == 0) {
        int talking = accept(listening, NULL, NULL);
        send(talking, "OK MPD 0.24.0\n", 14, 0);
        close(talking);
        _exit(0);
    }
    close(listening);

    Mpd *mpd = Mpd_Connect("127.0.0.1", port);
    CHECK_AND_FAIL(mpd != NULL);

    uint8_t *bytes = (uint8_t *)1;
    size_t size = 1;
    MpdPicture answer = Mpd_ReadPicture(mpd, "Album/Song.mp3", &bytes, &size);
    Mpd_Close(mpd);
    waitpid(child, NULL, 0);

    CHECK(answer == MPD_PICTURE_BROKEN);
    CHECK(bytes == NULL);
    CHECK(size == 0u);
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

    CHECK_RUN(should_read_a_picture_chunk_by_chunk);
    CHECK_RUN(should_report_a_connection_that_died);
    return CHECK_RESULT();
}
