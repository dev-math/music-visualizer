#ifndef PLATFORM_MPD_H
#define PLATFORM_MPD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What someone else's music player is doing, read over MPD's text protocol.
// This is how the visualizer follows playback it does not own: MPD says which
// file is playing and how far into it, and the rest of the program decodes
// that file and analyses the window under the cursor, exactly as it does for
// a track of its own. Nothing is played here.
//
// The path MPD reports is relative to its own music directory, which it does
// not reveal over the network, so the caller has to know that directory. The
// cover art is the exception: MPD will hand that over itself, so a picture
// needs no access to the library at all.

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

// --- cover art --------------------------------------------------------
//
// MPD reads the picture out of the song file for us, which is the whole
// point: the visualizer can show a cover for music whose files it cannot
// reach at all. What comes back is the picture's own bytes -- a JPEG or a
// PNG, exactly as the file stores them -- not pixels. Decoding is
// platform/decoder's business.

// Covers run from a few kilobytes to about a megabyte. The cap is what stops
// a wrong answer from being believed into a huge allocation; a bigger picture
// is refused out loud rather than half-read.
enum { MPD_PICTURE_MAX = 8 * 1024 * 1024 };

typedef enum {
    MPD_PICTURE_READ,   // bytes were read; the caller frees them
    MPD_PICTURE_NONE,   // this song has none, which is nobody's fault
    MPD_PICTURE_BROKEN, // the connection is unusable; reconnect to retry
} MpdPicture;

// Asks MPD for the picture embedded in `uri` (a path as `MpdStatus.file`
// reports it), gathering however many chunks MPD chooses to answer in.
// `*outBytes` is malloc'd on MPD_PICTURE_READ and left NULL otherwise, so
// only that one case has anything to free.
MpdPicture Mpd_ReadPicture(Mpd *mpd, const char *uri, uint8_t **outBytes,
                           size_t *outSize);

// The protocol's `key: value` lines up to a terminating `OK`, parsed without
// a socket in sight -- which is how the parsing is tested. Keys this program
// has no use for are ignored; an `ACK` error line, an unknown state, a
// malformed number, a missing `state` or a reply with no `OK` are all
// refused, and the reason is printed.
bool Mpd_ParseStatus(const char *response, MpdStatus *outStatus);

typedef struct {
    size_t total; // bytes in the whole picture, 0 when there is none
    size_t chunk; // how many of them are in this reply
} MpdPictureHeader;

// The `size:`/`type:`/`binary:` lines a `readpicture` reply opens with, up to
// and including its `binary` line -- parsed without a socket, which is how
// the arithmetic is tested. A reply that is only `OK` is a song with no
// picture: true, with a zeroed header. An `ACK`, a size that is not a number,
// a chunk larger than the whole, or a chunk of nothing inside a picture that
// has bytes left are all refused, and the reason is printed.
bool Mpd_ParsePictureHeader(const char *response, MpdPictureHeader *outHeader);

#endif
