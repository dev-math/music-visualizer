#ifndef APP_FOLLOW_H
#define APP_FOLLOW_H

#include "app/show.h"
#include <stdbool.h>
#include <stddef.h>

// Frames driven by someone else's music player. MPD says which file is
// playing and how far into it; this decodes that file and measures the window
// under the cursor, so the scene reacts to music this program never played.
// Nothing here opens an audio device -- MPD is making the sound.
//
// It never ends a show. MPD being stopped, paused, unreachable or playing a
// radio stream we cannot decode all fall back to the idle animation, and the
// connection is retried: a visualiser that quit because the player was
// stopped would be useless.
typedef struct Follow Follow;

// host and library are borrowed, not copied: they normally come from argv,
// which outlives the show. MPD does not have to be running yet. Returns NULL
// only if memory ran out.
Follow *Follow_Create(const char *host, int port, const char *library);

FrameSource Follow_Source(Follow *follow);

void Follow_Destroy(Follow *follow);

// Where a song MPD named actually lives: its library directory joined to the
// path MPD reports, which is relative to it. False, with nothing written, if
// the two do not fit in `size`. Exposed so the joining rule can be checked
// directly instead of inferred from a failed decode.
bool Follow_ResolvePath(const char *library, const char *file, char *out,
                        size_t size);

#endif
