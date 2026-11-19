#ifndef APP_FOLLOW_H
#define APP_FOLLOW_H

#include "app/show.h"
#include <stdbool.h>
#include <stddef.h>

// Frames driven by someone else's music player. Two channels, both from MPD:
// its socket says what is playing and hands over the cover art, while its
// `fifo` output carries the samples it is sending to the speakers. The scene
// therefore reacts to music this program never played, never decoded and
// never opened a file for. Nothing here opens an audio device -- MPD is
// making the sound.
//
// Taking the sound from the pipe rather than from the song file is what frees
// this from the music library altogether: radio streams, files in formats
// this program cannot decode and files it cannot even reach all look the
// same through a pipe, because what arrives is what is being played. Seeking
// and crossfading come for free for the same reason -- there is no cursor to
// keep in step, only the sound of the moment.
//
// It never ends a show. MPD being stopped, paused or unreachable, and the
// pipe being missing or silent, all fall back to the idle animation, and both
// the socket and the pipe are retried: a visualiser that quit because the
// player was stopped would be useless.
typedef struct Follow Follow;

// host and fifo are borrowed, not copied: they normally come from argv, which
// outlives the show. Neither MPD nor its pipe has to exist yet. Returns NULL
// only if memory ran out.
Follow *Follow_Create(const char *host, int port, const char *fifo);

FrameSource Follow_Source(Follow *follow);

void Follow_Destroy(Follow *follow);

#endif
