#ifndef PLATFORM_SPEAKER_H
#define PLATFORM_SPEAKER_H

#include "platform/decoder.h"
#include <stdbool.h>

// Plays a decoded track and says how far playback has got, so a frame can
// analyse the samples the listener is hearing right now. Like the window,
// this is SDL's side of the fence: it is excluded from the test binaries.

bool Speaker_Open(int sampleRate);

// Tops the device's queue up from the track, starting where the last call
// left off. Call it once per frame; it returns false if the track has been
// fed to the end.
bool Speaker_Feed(const AudioTrack *track);

// Index of the sample being heard now: what has been handed to the device,
// minus what is still waiting in its queue.
int Speaker_PlayedSamples(void);

void Speaker_Close(void);

#endif
