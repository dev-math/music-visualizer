#include "app/follow.h"

#include "core/features.h"
#include "core/scene.h"
#include "draw/image.h"
#include "platform/clock.h"
#include "platform/decoder.h"
#include "platform/mpd.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Four times a second is far more often than a song changes and far less
// often than a frame, so the socket never gets in the frame loop's way.
static const double POLL_SECONDS = 0.25;

// When nobody is answering, back off: retrying at the polling rate would
// print a connection error four times a second.
static const double RETRY_SECONDS = 2.0;

struct Follow {
    const char *host; // borrowed from argv
    int port;
    const char *library;

    Mpd *mpd;
    MpdStatus status;
    double statusAt;   // clock reading when the status was taken
    double nextPollAt; // clock reading of the next poll

    char loaded[MPD_PATH_MAX]; // the song we have already dealt with
    AudioTrack track;          // empty when it could not be decoded
    Image *cover;              // its cover art, or NULL when it has none
    FeatureTracker tracker;

    FrameClock clock;
    bool started;
};

bool Follow_ResolvePath(const char *library, const char *file, char *out,
                        size_t size) {
    assert(library != NULL && file != NULL && out != NULL && size > 0);

    int written = snprintf(out, size, "%s/%s", library, file);
    if (written < 0 || (size_t)written >= size) {
        fprintf(stderr,
                "ERROR: the path %s/%s does not fit in the %zu bytes this "
                "program holds a path in\n",
                library, file, size);
        out[0] = '\0';
        return false;
    }
    return true;
}

static void forget_connection(Follow *follow) {
    Mpd_Close(follow->mpd);
    follow->mpd = NULL;
    follow->status = (MpdStatus){0};
}

// The cover art of the song MPD is playing, as an image of our own. MPD reads
// the picture out of the file itself and hands over its bytes, so this needs
// no access to the library at all -- which is the point: the cover works for
// music whose files this program cannot reach.
//
// NULL covers every way that can come to nothing: the song has no picture
// (much the commonest), MPD is too old to know the command, or the bytes do
// not decode. Only a connection that broke matters beyond this song, and
// `outBroken` is how it is reported -- closing the socket here would clear
// the status the caller is still reading the song's name out of.
//
// The decoder deals in raw pixels because platform/ must not know about
// draw/, so the wrapping into an Image happens here.
static Image *load_cover(Mpd *mpd, const char *uri, bool *outBroken) {
    uint8_t *bytes = NULL;
    size_t size = 0;
    MpdPicture answer = Mpd_ReadPicture(mpd, uri, &bytes, &size);
    *outBroken = answer == MPD_PICTURE_BROKEN;
    if (answer != MPD_PICTURE_READ)
        return NULL;

    uint32_t *pixels = NULL;
    int width = 0, height = 0;
    bool decoded = Decoder_DecodeCover(bytes, size, &pixels, &width, &height);
    free(bytes);
    if (!decoded)
        return NULL;

    Image *cover = Image_FromPixels(pixels, width, height);
    free(pixels);
    return cover;
}

// A song we have not seen before has to be decoded, because MPD gives us its
// name and not its samples. The name is recorded even when decoding fails --
// a radio stream is not going to start working, and retrying it four times a
// second would be worse than idling. False means the connection broke while
// the cover was being read and the caller should drop it; this song keeps
// whatever it got, rather than being decoded again on the next poll.
static bool load_current_song(Follow *follow) {
    if (strcmp(follow->status.file, follow->loaded) == 0)
        return true;

    AudioTrack_Destroy(&follow->track);
    follow->track = (AudioTrack){0};
    // The cover goes with the track it came from. Freeing it here, before
    // the next one is fetched, is what stops the song that just ended
    // leaving its picture on screen over the song that just started.
    Image_Destroy(follow->cover);
    follow->cover = NULL;
    FeatureTracker_Init(&follow->tracker);
    snprintf(follow->loaded, sizeof follow->loaded, "%s", follow->status.file);
    if (follow->status.file[0] == '\0')
        return true;

    // Asked for before the audio and regardless of it: the picture does not
    // come from the file, so a song this program cannot decode still wears
    // the right cover over the idle animation.
    bool broken = false;
    follow->cover = load_cover(follow->mpd, follow->status.file, &broken);

    char path[MPD_PATH_MAX * 2];
    if (Follow_ResolvePath(follow->library, follow->status.file, path,
                           sizeof path) &&
        Decoder_LoadTrack(path, &follow->track))
        fprintf(stderr, "following %s\n", follow->status.file);
    return !broken;
}

static void poll_mpd(Follow *follow, double now) {
    if (follow->mpd == NULL)
        follow->mpd = Mpd_Connect(follow->host, follow->port);

    bool answered =
        follow->mpd != NULL && Mpd_Poll(follow->mpd, &follow->status);
    if (answered) {
        follow->statusAt = now;
        answered = load_current_song(follow);
    }
    if (!answered)
        forget_connection(follow);

    follow->nextPollAt =
        now + (follow->mpd != NULL ? POLL_SECONDS : RETRY_SECONDS);
}

// Where MPD is in the song right now: what it last told us, plus however
// long ago that was -- but only while it is actually playing. A paused
// player stays where it stopped.
static double cursor_seconds(const Follow *follow, double now) {
    if (follow->status.state != MPD_PLAYING)
        return follow->status.elapsed;
    return follow->status.elapsed + (now - follow->statusAt);
}

static void measure(Follow *follow, double now, FrameParams *outParams) {
    // Handed over before anything is measured, and so whatever the sound is
    // doing: the cover came from MPD rather than from the song file, so a
    // track that could not be decoded still has its picture.
    outParams->cover = follow->cover;

    if (follow->status.state == MPD_STOPPED || follow->track.sampleCount == 0) {
        outParams->audio = Features_Idle(outParams->seconds);
        return;
    }

    double at = cursor_seconds(follow, now) * follow->track.sampleRate;
    if (at < 0.0 || at + FEATURES_WINDOW > follow->track.sampleCount) {
        outParams->audio = Features_Idle(outParams->seconds);
        return;
    }

    outParams->audio = FeatureTracker_Advance(
        &follow->tracker, follow->track.samples, follow->track.sampleCount,
        (int)at, follow->track.sampleRate);
    FrameParams_SetMusic(outParams, &follow->tracker);
}

static bool follow_next(void *state, FrameParams *outParams) {
    Follow *follow = state;

    double now = Clock_Seconds();
    if (!follow->started) {
        FrameClock_Start(&follow->clock, now);
        follow->started = true;
    }
    outParams->seconds = FrameClock_Advance(&follow->clock, now);

    if (now >= follow->nextPollAt)
        poll_mpd(follow, now);

    measure(follow, now, outParams);
    return true;
}

Follow *Follow_Create(const char *host, int port, const char *library) {
    assert(host != NULL && port > 0 && library != NULL);

    Follow *follow = calloc(1, sizeof *follow);
    if (follow == NULL)
        return NULL;

    follow->host = host;
    follow->port = port;
    follow->library = library;
    FeatureTracker_Init(&follow->tracker);
    return follow;
}

FrameSource Follow_Source(Follow *follow) {
    assert(follow != NULL);
    return (FrameSource){.name = "mpd", .Next = follow_next, .state = follow};
}

void Follow_Destroy(Follow *follow) {
    if (follow == NULL)
        return;
    Mpd_Close(follow->mpd);
    Image_Destroy(follow->cover);
    AudioTrack_Destroy(&follow->track);
    free(follow);
}
