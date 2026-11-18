#ifndef PLATFORM_MPD_INTERNAL_H
#define PLATFORM_MPD_INTERNAL_H

#include "platform/mpd.h"

#include <stddef.h>

// What the two halves of the MPD client share. MPD's text replies and its
// binary ones are read in completely different ways -- a text reply ends at a
// line saying OK, while a picture's bytes may contain that line and so have
// to be counted instead -- which is why they are separate files. The socket
// and the line handling are common to both.
//
// Not for anyone outside platform/mpd*.c: the connection is an opaque handle
// everywhere else, and should stay one.

// One line of the protocol. The longest thing we read is a path plus its
// key, and anything longer is refused.
enum { LINE_MAX_LENGTH = MPD_PATH_MAX + 64 };

struct Mpd {
    int socket;
};

// Copies the next line into out without its newline. False at the end of the
// input or when the line is too long to hold.
bool Mpd_NextLine(const char **cursor, char *out, size_t size);

// Splits "key: value" in place. A line without ": " is not a field.
bool Mpd_SplitField(char *line, char **outKey, char **outValue);

bool Mpd_SendAll(int socketHandle, const char *text);

#endif
