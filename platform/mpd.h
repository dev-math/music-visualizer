#ifndef PLATFORM_MPD_H
#define PLATFORM_MPD_H

#include <stdbool.h>

// What someone else's music player is doing, read over MPD's text protocol.
// This is how the visualizer follows playback it does not own: MPD says which
// file is playing and how far into it, and the rest of the program decodes
// that file and analyses the window under the cursor, exactly as it does for
// a track of its own. Nothing is played here.
//
// The path MPD reports is relative to its own music directory, which it does
// not reveal over the network, so the caller has to know that directory.

// Long enough for a deep library path; a longer one is refused rather than
// truncated into the name of some other file.
enum { MPD_PATH_MAX = 512 };

typedef enum {
    MPD_STOPPED,
    MPD_PLAYING,
    MPD_PAUSED,
} MpdState;

typedef struct {
    MpdState state;
    char file[MPD_PATH_MAX]; // empty when nothing is loaded
    double elapsed;          // seconds into the song
    double duration;         // seconds in total, 0 when unknown
} MpdStatus;

typedef struct Mpd Mpd;

// Opens a connection and reads the server's greeting. Prints the reason and
// returns NULL if the host cannot be resolved, the port refuses, or whatever
// answers is not MPD. Reads and writes time out after a second, so a wedged
// server cannot freeze the frame loop.
Mpd *Mpd_Connect(const char *host, int port);

// One round trip: `status` and `currentsong` as a single command list. False
// means the connection is no longer usable (it is closed and the reason
// printed); the caller should reconnect rather than retry on this handle.
bool Mpd_Poll(Mpd *mpd, MpdStatus *outStatus);

// Safe on NULL, so a failed connect needs no special case.
void Mpd_Close(Mpd *mpd);

// The protocol's `key: value` lines up to a terminating `OK`, parsed without
// a socket in sight -- which is how the parsing is tested. Keys this program
// has no use for are ignored; an `ACK` error line, an unknown state, a
// malformed number, a missing `state` or a reply with no `OK` are all
// refused, and the reason is printed.
bool Mpd_ParseStatus(const char *response, MpdStatus *outStatus);

#endif
