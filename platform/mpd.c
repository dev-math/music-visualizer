// getaddrinfo and the socket calls are POSIX, and -std=c17 hides them unless
// a feature macro asks for them. The test build passes this on the command
// line for fork(); the app build does not, so the file asks for itself.
#define _POSIX_C_SOURCE 200809L

#include "platform/mpd_internal.h"

#include <assert.h>
#include <errno.h>
#include <netdb.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

// A wedged server must not stall the visuals: one second is far longer than a
// loopback round trip and far shorter than a dropped frame matters.
static const long TIMEOUT_SECONDS = 1;

bool Mpd_NextLine(const char **cursor, char *out, size_t size) {
    if (**cursor == '\0')
        return false;

    const char *end = strchr(*cursor, '\n');
    size_t length = end != NULL ? (size_t)(end - *cursor) : strlen(*cursor);
    if (length >= size) {
        fprintf(stderr,
                "ERROR: mpd sent a line of %zu bytes, over the %zu "
                "this program can hold\n",
                length, size - 1);
        return false;
    }

    memcpy(out, *cursor, length);
    out[length] = '\0';
    *cursor = end != NULL ? end + 1 : *cursor + length;
    return true;
}

static bool parse_state(const char *value, MpdState *outState) {
    if (strcmp(value, "play") == 0)
        *outState = MPD_PLAYING;
    else if (strcmp(value, "pause") == 0)
        *outState = MPD_PAUSED;
    else if (strcmp(value, "stop") == 0)
        *outState = MPD_STOPPED;
    else
        return false;
    return true;
}

// strtod tells us where it stopped, which is how a value that is only partly
// a number ("12abc", "soon") is caught instead of silently becoming 12 or 0.
static bool parse_seconds(const char *value, double *outSeconds) {
    char *end = NULL;
    double parsed = strtod(value, &end);
    if (end == value || *end != '\0')
        return false;
    *outSeconds = parsed;
    return true;
}

static bool apply_field(const char *key, const char *value, MpdStatus *status,
                        bool *outSawState) {
    if (strcmp(key, "state") == 0) {
        *outSawState = true;
        return parse_state(value, &status->state);
    }
    if (strcmp(key, "elapsed") == 0)
        return parse_seconds(value, &status->elapsed);
    if (strcmp(key, "duration") == 0)
        return parse_seconds(value, &status->duration);
    if (strcmp(key, "file") == 0) {
        if (strlen(value) >= sizeof status->file)
            return false;
        // Both commands in the list can carry a path; they describe the same
        // song, so the first one answers the question.
        if (status->file[0] == '\0')
            memcpy(status->file, value, strlen(value) + 1);
        return true;
    }
    return true; // everything else is someone else's business
}

bool Mpd_SplitField(char *line, char **outKey, char **outValue) {
    char *separator = strstr(line, ": ");
    if (separator == NULL)
        return false;
    *separator = '\0';
    *outKey = line;
    *outValue = separator + 2;
    return true;
}

bool Mpd_ParseStatus(const char *response, MpdStatus *outStatus) {
    assert(response != NULL && outStatus != NULL);

    *outStatus = (MpdStatus){0};
    const char *cursor = response;
    char line[LINE_MAX_LENGTH];
    bool sawState = false;

    while (Mpd_NextLine(&cursor, line, sizeof line)) {
        if (strcmp(line, "OK") == 0) {
            if (!sawState)
                fprintf(stderr, "ERROR: mpd sent no state\n");
            return sawState;
        }

        if (strncmp(line, "ACK", 3) == 0) {
            fprintf(stderr, "ERROR: mpd refused the request: %s\n", line);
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
        if (!apply_field(key, value, outStatus, &sawState)) {
            fprintf(stderr,
                    "ERROR: mpd's %s is not a value this program can use: "
                    "\"%s\"\n",
                    key, value);
            return false;
        }
    }

    fprintf(stderr, "ERROR: mpd's reply ended before its OK\n");
    return false;
}

// True once the reply's last line is its terminator. Both markers have to
// start a line, or a song titled "OK" would end the reply early.
static bool ends_the_reply(const char *reply, size_t filled) {
    if (filled < 3 || reply[filled - 1] != '\n')
        return false;

    const char *lastLine = reply;
    for (size_t i = filled - 1; i > 0; i--) {
        if (reply[i - 1] == '\n') {
            lastLine = reply + i;
            break;
        }
    }
    return strcmp(lastLine, "OK\n") == 0 || strncmp(lastLine, "ACK", 3) == 0;
}

// Reads until that terminator, which is what tells us the reply is whole:
// the protocol has no length prefix.
static bool read_reply(int socketHandle, char *out, size_t size) {
    size_t filled = 0;
    while (filled + 1 < size) {
        ssize_t taken = recv(socketHandle, out + filled, size - filled - 1, 0);
        if (taken <= 0) {
            fprintf(stderr, "ERROR: mpd connection lost: %s\n",
                    taken == 0 ? "closed by the server" : strerror(errno));
            return false;
        }
        filled += (size_t)taken;
        out[filled] = '\0';

        if (ends_the_reply(out, filled))
            return true;
    }
    fprintf(stderr, "ERROR: mpd sent more than the %zu bytes expected\n",
            size - 1);
    return false;
}

bool Mpd_SendAll(int socketHandle, const char *text) {
    size_t left = strlen(text);
    while (left > 0) {
        // MSG_NOSIGNAL, because writing to a connection the server has
        // already closed raises SIGPIPE, and the default for that signal is
        // to kill the process. A visualizer that died because mpd restarted
        // would be exactly the thing this module exists to avoid: the error
        // has to come back as EPIPE so the caller can reconnect.
        ssize_t sent = send(socketHandle, text, left, MSG_NOSIGNAL);
        if (sent <= 0) {
            fprintf(stderr, "ERROR: cannot talk to mpd: %s\n", strerror(errno));
            return false;
        }
        text += sent;
        left -= (size_t)sent;
    }
    return true;
}

static void set_timeouts(int socketHandle) {
    struct timeval limit = {.tv_sec = TIMEOUT_SECONDS, .tv_usec = 0};
    setsockopt(socketHandle, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
    setsockopt(socketHandle, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
}

// Walks every address the name resolves to, so a host answering on IPv6 as
// well as IPv4 works without the caller choosing.
static int connect_to(const char *host, int port) {
    char service[16];
    snprintf(service, sizeof service, "%d", port);

    struct addrinfo wanted = {.ai_family = AF_UNSPEC,
                              .ai_socktype = SOCK_STREAM};
    struct addrinfo *found = NULL;
    int failure = getaddrinfo(host, service, &wanted, &found);
    if (failure != 0) {
        fprintf(stderr, "ERROR: cannot find mpd at %s:%d: %s\n", host, port,
                gai_strerror(failure));
        return -1;
    }

    int opened = -1;
    for (struct addrinfo *at = found; at != NULL && opened < 0;
         at = at->ai_next) {
        opened = socket(at->ai_family, at->ai_socktype, at->ai_protocol);
        if (opened < 0)
            continue;
        set_timeouts(opened);
        if (connect(opened, at->ai_addr, at->ai_addrlen) == 0)
            break;
        close(opened);
        opened = -1;
    }

    freeaddrinfo(found);
    if (opened < 0)
        fprintf(stderr, "ERROR: cannot reach mpd at %s:%d: %s\n", host, port,
                strerror(errno));
    return opened;
}

// MPD opens with "OK MPD <version>"; anything else means something other
// than MPD is listening there.
static bool read_greeting(int socketHandle) {
    char greeting[128];
    ssize_t taken = recv(socketHandle, greeting, sizeof greeting - 1, 0);
    if (taken <= 0) {
        fprintf(stderr, "ERROR: mpd said nothing on connect\n");
        return false;
    }
    greeting[taken] = '\0';
    if (strncmp(greeting, "OK MPD", 6) == 0)
        return true;

    fprintf(stderr, "ERROR: that is not mpd: it answered %s", greeting);
    return false;
}

// MPD hands a picture over in chunks of its own choosing, and the default is
// 8 KiB -- ninety-odd round trips for a megabyte cover, in the middle of the
// frame loop. Asking once per connection for a bigger chunk makes the usual
// cover arrive whole. The answer is deliberately not inspected: a server too
// old to know the command refuses it, and the chunk loop works either way,
// so there is nothing to decide on.
static void raise_binary_limit(int socketHandle) {
    static const char *const REQUEST = "binarylimit 1048576\n";
    char reply[LINE_MAX_LENGTH];
    if (Mpd_SendAll(socketHandle, REQUEST))
        read_reply(socketHandle, reply, sizeof reply);
}

Mpd *Mpd_Connect(const char *host, int port) {
    assert(host != NULL && port > 0);

    int opened = connect_to(host, port);
    if (opened < 0)
        return NULL;
    if (!read_greeting(opened)) {
        close(opened);
        return NULL;
    }
    raise_binary_limit(opened);

    Mpd *mpd = calloc(1, sizeof *mpd);
    if (mpd == NULL) {
        close(opened);
        return NULL;
    }
    mpd->socket = opened;
    return mpd;
}

bool Mpd_Poll(Mpd *mpd, MpdStatus *outStatus) {
    assert(mpd != NULL && outStatus != NULL);

    // One command list is one round trip, and the two replies arrive as one
    // run of fields with a single OK at the end.
    static const char *const REQUEST = "command_list_begin\n"
                                       "status\n"
                                       "currentsong\n"
                                       "command_list_end\n";
    char reply[4096];
    if (!Mpd_SendAll(mpd->socket, REQUEST) ||
        !read_reply(mpd->socket, reply, sizeof reply))
        return false;

    return Mpd_ParseStatus(reply, outStatus);
}

void Mpd_Close(Mpd *mpd) {
    if (mpd == NULL)
        return;
    close(mpd->socket);
    free(mpd);
}
