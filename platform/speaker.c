#include "platform/speaker.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_init.h>
#include <stdio.h>

// Roughly a quarter second of slack: enough that a slow frame never starves
// the device, short enough that the playback cursor stays close to what is
// actually coming out of the speakers.
static const int QUEUE_AHEAD_SAMPLES = 11025;

static SDL_AudioStream *stream;
static int fedSamples;

bool Speaker_Open(int sampleRate) {
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        fprintf(stderr, "Couldn't initialize SDL audio: %s\n", SDL_GetError());
        return false;
    }

    SDL_AudioSpec spec = {SDL_AUDIO_F32, 1, sampleRate};
    stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec,
                                       NULL, NULL);
    if (stream == NULL) {
        fprintf(stderr, "Couldn't open the audio device: %s\n", SDL_GetError());
        return false;
    }

    fedSamples = 0;
    return SDL_ResumeAudioStreamDevice(stream);
}

static int queued_samples(void) {
    int queuedBytes = SDL_GetAudioStreamQueued(stream);
    return queuedBytes < 0 ? 0 : queuedBytes / (int)sizeof(float);
}

bool Speaker_Feed(const AudioTrack *track) {
    if (stream == NULL || fedSamples >= track->sampleCount)
        return false;

    int wanted = QUEUE_AHEAD_SAMPLES - queued_samples();
    if (wanted <= 0)
        return true;
    if (wanted > track->sampleCount - fedSamples)
        wanted = track->sampleCount - fedSamples;

    if (!SDL_PutAudioStreamData(stream, track->samples + fedSamples,
                                wanted * (int)sizeof(float))) {
        fprintf(stderr, "Couldn't queue audio: %s\n", SDL_GetError());
        return false;
    }

    fedSamples += wanted;
    return true;
}

int Speaker_PlayedSamples(void) {
    if (stream == NULL)
        return 0;
    int played = fedSamples - queued_samples();
    return played < 0 ? 0 : played;
}

void Speaker_Close(void) {
    if (stream != NULL)
        SDL_DestroyAudioStream(stream);
    stream = NULL;
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}
