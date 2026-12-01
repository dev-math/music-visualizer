#include "app/follow.h"

#include "core/features.h"
#include "core/scene.h"
#include "draw/image.h"
#include "platform/clock.h"
#include "platform/decoder.h"
#include "platform/mpd.h"
#include "platform/stream.h"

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

// How long the pipe may stay empty before the show treats it as silence. The
// pipe carries about a third of a second, and the player writes to it in
// chunks, so a gap of a frame or two is ordinary; half a second of nothing is
// a player that has stopped.
static const double SILENCE_SECONDS = 0.5;

struct Follow {
    const char *host; // borrowed from argv
    int port;
    const char *fifo; // borrowed from argv

    Mpd *mpd;
    MpdStatus status;
    double nextPollAt; // clock reading of the next poll

    Stream *stream;            // the sound itself, as the player plays it
    char loaded[MPD_PATH_MAX]; // the song we have already dealt with
    Image *cover;              // its cover art, or NULL when it has none
    // The colours of that cover, taken once when it arrives rather than once
    // a frame: they cannot change until the song does, and reading them is a
    // pass over every pixel of the picture.
    ImagePalette palette;
    FeatureTracker tracker;
    AudioFeatures heard; // what the windows that last arrived measured
    double heardAt;      // clock reading when they did

    FrameClock clock;
    bool started;
};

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

// A song we have not seen before brings one thing with it: its cover. The
// sound needs nothing done at all, because it is already arriving through the
// pipe -- which is the whole reason this program no longer needs to reach the
// song file, or even know where it lives.
//
// The name is recorded before the cover is fetched, so a song whose picture
// cannot be read is not asked about again four times a second. False means
// the connection broke while the cover was being read and the caller should
// drop it.
//
// The feature tracker is deliberately NOT reset here. Its history is the last
// second of sound, and through a pipe the sound runs on across a track change
// exactly as it does out of the speakers; blanking it would dim the visuals
// for a second at every song.
static bool load_current_song(Follow *follow) {
    if (strcmp(follow->status.file, follow->loaded) == 0)
        return true;

    // The cover goes with the track it came from. Freeing it here, before
    // the next one is fetched, is what stops the song that just ended
    // leaving its picture on screen over the song that just started.
    Image_Destroy(follow->cover);
    follow->cover = NULL;
    follow->palette = (ImagePalette){0};
    snprintf(follow->loaded, sizeof follow->loaded, "%s", follow->status.file);
    if (follow->status.file[0] == '\0')
        return true;

    bool broken = false;
    follow->cover = load_cover(follow->mpd, follow->status.file, &broken);
    if (follow->cover != NULL)
        follow->palette = Image_Palette(follow->cover);
    if (!broken)
        fprintf(stderr, "following %s\n", follow->status.file);
    return !broken;
}

static void poll_mpd(Follow *follow, double now) {
    if (follow->mpd == NULL)
        follow->mpd = Mpd_Connect(follow->host, follow->port);
    // Retried on the same schedule as the socket, and for the same reason:
    // the player's pipe may well appear after this program started.
    if (follow->stream == NULL)
        follow->stream = Stream_Open(follow->fifo);

    bool answered =
        follow->mpd != NULL && Mpd_Poll(follow->mpd, &follow->status);
    if (answered)
        answered = load_current_song(follow);
    if (!answered)
        forget_connection(follow);

    bool ready = follow->mpd != NULL && follow->stream != NULL;
    follow->nextPollAt = now + (ready ? POLL_SECONDS : RETRY_SECONDS);
}

// Takes whatever sound has arrived since the last frame and measures it.
//
// Every frame, not at the polling rate: the pipe holds about a third of a
// second, so looking only four times a second would both show the sound late
// and, on a slow frame, lose the part that did not fit. There is no cursor to
// seek with here -- a pipe has no position, only "what has arrived" -- so a
// seek, a crossfade or a skipped track needs no handling at all. It simply
// sounds different the next frame.
static void hear(Follow *follow, double now) {
    if (follow->stream == NULL)
        return;

    const float *windows = NULL;
    int count = Stream_Drain(follow->stream, FEATURES_WINDOW, &windows);
    if (count == 0)
        return;

    // The rate the player was told to write at, which is the one rate this
    // program works in.
    follow->heard = FeatureTracker_UpdateWindows(&follow->tracker, windows,
                                                 count, DECODER_SAMPLE_RATE);
    follow->heardAt = now;
}

static void measure(Follow *follow, double now, FrameParams *outParams) {
    // Handed over before anything is measured, and so whatever the sound is
    // doing: the cover came from MPD rather than from the song file, so a
    // track whose sound never arrives still has its picture.
    outParams->cover = follow->cover;
    FrameParams_SetPalette(outParams, &follow->palette);
    hear(follow, now);

    // Sound that stopped arriving is a player that stopped playing, was
    // paused, or went away. Idling is the answer to all three, rather than
    // holding the last window on screen for as long as the show runs.
    if (now - follow->heardAt > SILENCE_SECONDS) {
        outParams->audio = Features_Idle(outParams->seconds);
        return;
    }

    outParams->audio = follow->heard;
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

Follow *Follow_Create(const char *host, int port, const char *fifo) {
    assert(host != NULL && port > 0 && fifo != NULL);

    Follow *follow = calloc(1, sizeof *follow);
    if (follow == NULL)
        return NULL;

    follow->host = host;
    follow->port = port;
    follow->fifo = fifo;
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
    Stream_Close(follow->stream);
    Image_Destroy(follow->cover);
    free(follow);
}
