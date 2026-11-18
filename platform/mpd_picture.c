// recv and the socket calls are POSIX, and -std=c17 hides them unless a
// feature macro asks for them. The test build passes this on the command line
// for fork(); the app build does not, so the file asks for itself.
#define _POSIX_C_SOURCE 200809L

#include "platform/mpd_internal.h"

#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

// Reading a picture out of MPD. This is the half of the protocol that is not
// text: a reply carrying a picture cannot be read the way the others are,
// because the picture's bytes may contain anything -- a line saying OK among
// them -- so there is no terminator to scan for. The header says how many
// bytes follow and exactly that many have to be counted out.

// A byte count, which has to be a whole non-negative number and nothing
// else: the picture sizes are allocation sizes, so "12abc" becoming 12 is
// the kind of thing that reads half a file into a buffer sized for all of it.
static bool parse_count(const char *value, size_t *outCount) {
    char *end = NULL;
    unsigned long long parsed = strtoull(value, &end, 10);
    if (end == value || *end != '\0' || value[0] == '-' ||
        parsed > (unsigned long long)MPD_PICTURE_MAX)
        return false;
    *outCount = (size_t)parsed;
    return true;
}

// Checks a header against itself before anything is allocated from it. The
// chunk of nothing is the one that matters most: a picture with bytes left to
// fetch and none arriving is a loop that never ends.
static bool header_is_usable(MpdPictureHeader header) {
    if (header.chunk > header.total) {
        fprintf(stderr,
                "ERROR: mpd sent a %zu byte chunk of a %zu byte picture\n",
                header.chunk, header.total);
        return false;
    }
    if (header.chunk == 0 && header.total > 0) {
        fprintf(stderr, "ERROR: mpd sent none of a %zu byte picture\n",
                header.total);
        return false;
    }
    return true;
}

bool Mpd_ParsePictureHeader(const char *response, MpdPictureHeader *outHeader) {
    assert(response != NULL && outHeader != NULL);

    *outHeader = (MpdPictureHeader){0};
    const char *cursor = response;
    char line[LINE_MAX_LENGTH];
    bool sawTotal = false;

    while (Mpd_NextLine(&cursor, line, sizeof line)) {
        // A song with no picture answers with nothing but the terminator,
        // which is the ordinary case and leaves the header zeroed.
        if (strcmp(line, "OK") == 0)
            return true;

        if (strncmp(line, "ACK", 3) == 0) {
            fprintf(stderr, "ERROR: mpd has no picture to give: %s\n", line);
            return false;
        }

        char *key = NULL;
        char *value = NULL;
        if (!Mpd_SplitField(line, &key, &value)) {
            fprintf(stderr,
                    "ERROR: mpd sent a line that is not \"key: value\": %s\n",
                    line);
            return false;
        }

        bool total = strcmp(key, "size") == 0;
        bool chunk = strcmp(key, "binary") == 0;
        if ((total || chunk) &&
            !parse_count(value,
                         total ? &outHeader->total : &outHeader->chunk)) {
            fprintf(stderr,
                    "ERROR: mpd's picture %s is not a byte count this program "
                    "can use: \"%s\"\n",
                    key, value);
            return false;
        }
        sawTotal = sawTotal || total;

        // `binary` is the last line before the bytes themselves, so the
        // header ends there whatever else it carried.
        if (chunk) {
            if (!sawTotal) {
                fprintf(stderr, "ERROR: mpd sent a picture chunk with no "
                                "size to fit it into\n");
                return false;
            }
            return header_is_usable(*outHeader);
        }
    }

    fprintf(stderr, "ERROR: mpd's picture reply ended before its bytes\n");
    return false;
}
// A buffer the socket is read into once and both halves take from: lines for
// the header, a flat run of bytes for the picture itself.

enum { INCOMING_SIZE = 8192 };

typedef struct {
    int socket;
    uint8_t data[INCOMING_SIZE];
    size_t filled; // bytes in the buffer
    size_t used;   // how many of them are already taken
} Incoming;

// Makes room and reads. What is left unread moves to the front first, so a
// line split across two reads still ends up contiguous.
static bool incoming_more(Incoming *in) {
    if (in->used > 0) {
        memmove(in->data, in->data + in->used, in->filled - in->used);
        in->filled -= in->used;
        in->used = 0;
    }
    if (in->filled == sizeof in->data) {
        fprintf(stderr,
                "ERROR: mpd sent a header line over the %zu bytes this "
                "program can hold\n",
                sizeof in->data);
        return false;
    }

    ssize_t taken = recv(in->socket, in->data + in->filled,
                         sizeof in->data - in->filled, 0);
    if (taken <= 0) {
        fprintf(stderr, "ERROR: mpd connection lost: %s\n",
                taken == 0 ? "closed by the server" : strerror(errno));
        return false;
    }
    in->filled += (size_t)taken;
    return true;
}

// The next newline-terminated line, without its newline, waiting on the
// socket until one is there.
static bool incoming_line(Incoming *in, char *out, size_t size) {
    for (;;) {
        for (size_t at = in->used; at < in->filled; at++) {
            if (in->data[at] != '\n')
                continue;

            size_t length = at - in->used;
            if (length >= size) {
                fprintf(stderr,
                        "ERROR: mpd sent a line of %zu bytes, over the %zu "
                        "this program can hold\n",
                        length, size - 1);
                return false;
            }
            memcpy(out, in->data + in->used, length);
            out[length] = '\0';
            in->used = at + 1;
            return true;
        }
        if (!incoming_more(in))
            return false;
    }
}

static bool incoming_bytes(Incoming *in, uint8_t *out, size_t count) {
    while (count > 0) {
        if (in->used == in->filled && !incoming_more(in))
            return false;

        size_t ready = in->filled - in->used;
        size_t taking = ready < count ? ready : count;
        memcpy(out, in->data + in->used, taking);
        in->used += taking;
        out += taking;
        count -= taking;
    }
    return true;
}

// Collects the reply's header lines into one string, so the parsing can be
// the pure function above rather than something tangled up with the socket.
// The header ends at its `binary` line -- the last thing before the bytes --
// or at the terminator of a reply that carries no picture at all.
static bool gather_header(Incoming *in, char *out, size_t size) {
    size_t filled = 0;
    for (;;) {
        char line[LINE_MAX_LENGTH];
        if (!incoming_line(in, line, sizeof line))
            return false;

        int written = snprintf(out + filled, size - filled, "%s\n", line);
        if (written < 0 || (size_t)written >= size - filled) {
            fprintf(stderr,
                    "ERROR: mpd's picture header is over the %zu bytes this "
                    "program can hold\n",
                    size - 1);
            return false;
        }
        filled += (size_t)written;

        if (strncmp(line, "binary: ", 8) == 0 || strcmp(line, "OK") == 0 ||
            strncmp(line, "ACK", 3) == 0)
            return true;
    }
}

// After the bytes MPD writes a newline of its own and then the reply's OK.
// Reading both is what leaves the connection usable for the next chunk.
static bool finish_chunk(Incoming *in) {
    char line[LINE_MAX_LENGTH];
    if (!incoming_line(in, line, sizeof line))
        return false;
    if (line[0] != '\0') {
        fprintf(stderr, "ERROR: mpd ran the picture bytes into \"%s\"\n", line);
        return false;
    }
    if (!incoming_line(in, line, sizeof line))
        return false;
    if (strcmp(line, "OK") != 0) {
        fprintf(stderr, "ERROR: mpd ended a picture chunk with \"%s\"\n", line);
        return false;
    }
    return true;
}

// MPD's quoting: a double quote or a backslash inside the path has to be
// escaped, or the server reads the rest of the path as another argument. Song
// titles with a quote in them are not rare.
static bool quoted_path(const char *uri, char *out, size_t size) {
    size_t at = 0;
    for (const char *from = uri; *from != '\0'; from++) {
        bool special = *from == '"' || *from == '\\';
        if (at + (special ? 2u : 1u) >= size) {
            fprintf(stderr,
                    "ERROR: the path %s does not fit in the %zu bytes this "
                    "program quotes a path in\n",
                    uri, size - 1);
            return false;
        }
        if (special)
            out[at++] = '\\';
        out[at++] = *from;
    }
    out[at] = '\0';
    return true;
}

// Asks for the picture from `at` onwards and reads the header of the answer,
// stopping before its bytes: nothing can be read into until the header has
// said how big the picture is, so the two halves cannot be one step.
static bool ask_for_chunk(Mpd *mpd, Incoming *in, const char *uri, size_t at,
                          MpdPictureHeader *outHeader) {
    char path[MPD_PATH_MAX * 2];
    char request[sizeof path + 64];
    if (!quoted_path(uri, path, sizeof path))
        return false;
    snprintf(request, sizeof request, "readpicture \"%s\" %zu\n", path, at);

    char header[LINE_MAX_LENGTH * 4];
    return Mpd_SendAll(mpd->socket, request) &&
           gather_header(in, header, sizeof header) &&
           Mpd_ParsePictureHeader(header, outHeader);
}

// Takes the bytes the header promised and leaves the connection on the next
// reply's first line.
static bool take_chunk(Incoming *in, MpdPictureHeader header, uint8_t *picture,
                       size_t at) {
    if (header.chunk > header.total - at) {
        fprintf(stderr,
                "ERROR: mpd sent %zu bytes of a picture with %zu left\n",
                header.chunk, header.total - at);
        return false;
    }
    return incoming_bytes(in, picture + at, header.chunk) && finish_chunk(in);
}

MpdPicture Mpd_ReadPicture(Mpd *mpd, const char *uri, uint8_t **outBytes,
                           size_t *outSize) {
    assert(mpd != NULL && uri != NULL && outBytes != NULL && outSize != NULL);

    *outBytes = NULL;
    *outSize = 0;

    Incoming in = {.socket = mpd->socket};
    uint8_t *picture = NULL;
    size_t total = 0;
    size_t filled = 0;

    do {
        MpdPictureHeader header = {0};
        if (!ask_for_chunk(mpd, &in, uri, filled, &header)) {
            free(picture);
            // Either nothing was sent or the reply is half-read, so where the
            // connection stands is no longer known: it has to be dropped
            // rather than reused for the next poll.
            return MPD_PICTURE_BROKEN;
        }

        // Only the first answer can say there is no picture; a later one
        // saying so would mean the song changed underneath us, which is a
        // reason to give up on the picture rather than to keep asking.
        if (header.total == 0) {
            free(picture);
            return MPD_PICTURE_NONE;
        }

        if (picture == NULL) {
            total = header.total;
            picture = malloc(total);
            if (picture == NULL)
                return MPD_PICTURE_BROKEN;
        } else if (header.total != total) {
            fprintf(stderr,
                    "ERROR: mpd's picture changed size from %zu to %zu while "
                    "it was being read\n",
                    total, header.total);
            free(picture);
            return MPD_PICTURE_BROKEN;
        }

        if (!take_chunk(&in, header, picture, filled)) {
            free(picture);
            return MPD_PICTURE_BROKEN;
        }
        filled += header.chunk;
    } while (filled < total);

    *outBytes = picture;
    *outSize = total;
    return MPD_PICTURE_READ;
}
