#include "platform/decoder.h"
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/mathematics.h>
#include <libswresample/swresample.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

// ffmpeg is here to turn a container (mp3, m4a, ...) into samples and
// nothing else: its types stop at this file. Everything the visualizer does
// with the samples afterwards is our own code.

typedef struct {
    AVFormatContext *format;
    AVCodecContext *codec;
    SwrContext *resampler;
    int streamIndex;
    int capacity; // samples the track's buffer can hold
} Decoding;

static void report(const char *filepath, const char *what, int error) {
    char reason[AV_ERROR_MAX_STRING_SIZE] = "";
    av_strerror(error, reason, sizeof reason);
    fprintf(stderr, "ERROR: %s %s: %s\n", what, filepath, reason);
}

static void decoding_close(Decoding *decoding) {
    swr_free(&decoding->resampler);
    avcodec_free_context(&decoding->codec);
    avformat_close_input(&decoding->format);
}

static bool open_stream(const char *filepath, Decoding *decoding) {
    int error = avformat_open_input(&decoding->format, filepath, NULL, NULL);
    if (error < 0)
        return report(filepath, "cannot open", error), false;

    error = avformat_find_stream_info(decoding->format, NULL);
    if (error < 0)
        return report(filepath, "cannot read the streams of", error), false;

    const AVCodec *codec = NULL;
    decoding->streamIndex = av_find_best_stream(
        decoding->format, AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
    if (decoding->streamIndex < 0)
        return report(filepath, "found no audio stream in",
                      decoding->streamIndex),
               false;

    return true;
}

static bool open_codec(const char *filepath, Decoding *decoding) {
    const AVStream *stream = decoding->format->streams[decoding->streamIndex];
    const AVCodec *codec = avcodec_find_decoder(stream->codecpar->codec_id);
    decoding->codec = avcodec_alloc_context3(codec);
    if (decoding->codec == NULL)
        return report(filepath, "out of memory decoding", AVERROR(ENOMEM)),
               false;

    int error =
        avcodec_parameters_to_context(decoding->codec, stream->codecpar);
    if (error < 0)
        return report(filepath, "cannot set up the decoder for", error), false;

    error = avcodec_open2(decoding->codec, codec, NULL);
    if (error < 0)
        return report(filepath, "cannot open the decoder for", error), false;

    return true;
}

// Everything downstream wants one float per sample at a known rate, so the
// resampler also mixes however many channels the file has down to mono.
static bool open_resampler(const char *filepath, Decoding *decoding) {
    AVChannelLayout mono = AV_CHANNEL_LAYOUT_MONO;
    int error = swr_alloc_set_opts2(
        &decoding->resampler, &mono, AV_SAMPLE_FMT_FLT, DECODER_SAMPLE_RATE,
        &decoding->codec->ch_layout, decoding->codec->sample_fmt,
        decoding->codec->sample_rate, 0, NULL);
    if (error < 0)
        return report(filepath, "cannot resample", error), false;

    error = swr_init(decoding->resampler);
    if (error < 0)
        return report(filepath, "cannot resample", error), false;

    return true;
}

static bool reserve(AudioTrack *track, Decoding *decoding, int extra) {
    if (track->sampleCount + extra <= decoding->capacity)
        return true;
    if (extra > INT_MAX - track->sampleCount)
        return false;

    int wanted = decoding->capacity > 0 ? decoding->capacity : 1 << 16;
    while (wanted < track->sampleCount + extra) {
        if (wanted > INT_MAX / 2)
            return false;
        wanted *= 2;
    }

    float *grown = realloc(track->samples, (size_t)wanted * sizeof *grown);
    if (grown == NULL)
        return false;
    track->samples = grown;
    decoding->capacity = wanted;
    return true;
}

// frame == NULL drains whatever the resampler is still holding.
static bool convert(const AVFrame *frame, Decoding *decoding,
                    AudioTrack *track) {
    int inputRate = decoding->codec->sample_rate;
    int inputCount = frame != NULL ? frame->nb_samples : 0;
    int64_t pending =
        swr_get_delay(decoding->resampler, inputRate) + inputCount;
    int room = (int)av_rescale_rnd(pending, DECODER_SAMPLE_RATE, inputRate,
                                   AV_ROUND_UP);
    if (room <= 0)
        return true;
    if (!reserve(track, decoding, room))
        return false;

    uint8_t *output = (uint8_t *)(track->samples + track->sampleCount);
    const uint8_t **input =
        frame != NULL ? (const uint8_t **)frame->extended_data : NULL;
    int written =
        swr_convert(decoding->resampler, &output, room, input, inputCount);
    if (written < 0)
        return false;

    track->sampleCount += written;
    return true;
}

static bool drain_decoder(Decoding *decoding, AVFrame *frame,
                          AudioTrack *track) {
    for (;;) {
        int error = avcodec_receive_frame(decoding->codec, frame);
        if (error == AVERROR(EAGAIN) || error == AVERROR_EOF)
            return true;
        if (error < 0 || !convert(frame, decoding, track))
            return false;
    }
}

// Packets in, frames out: the decoder buffers internally, so a packet may
// yield no frame or several, and a final NULL packet flushes the rest.
static bool decode_all(const char *filepath, Decoding *decoding,
                       AudioTrack *track) {
    AVPacket *packet = av_packet_alloc();
    AVFrame *frame = av_frame_alloc();
    bool ok = packet != NULL && frame != NULL;

    while (ok && av_read_frame(decoding->format, packet) >= 0) {
        if (packet->stream_index == decoding->streamIndex)
            ok = avcodec_send_packet(decoding->codec, packet) >= 0 &&
                 drain_decoder(decoding, frame, track);
        av_packet_unref(packet);
    }

    ok = ok && avcodec_send_packet(decoding->codec, NULL) >= 0 &&
         drain_decoder(decoding, frame, track) &&
         convert(NULL, decoding, track);

    av_frame_free(&frame);
    av_packet_free(&packet);
    if (!ok)
        report(filepath, "failed while decoding", AVERROR_INVALIDDATA);
    return ok;
}

bool Decoder_LoadTrack(const char *filepath, AudioTrack *outTrack) {
    *outTrack = (AudioTrack){NULL, 0, 0};

    Decoding decoding = {0};
    bool ok = open_stream(filepath, &decoding) &&
              open_codec(filepath, &decoding) &&
              open_resampler(filepath, &decoding) &&
              decode_all(filepath, &decoding, outTrack);
    decoding_close(&decoding);

    if (!ok || outTrack->sampleCount == 0) {
        if (ok)
            fprintf(stderr, "ERROR: %s decoded to no samples\n", filepath);
        AudioTrack_Destroy(outTrack);
        return false;
    }

    outTrack->sampleRate = DECODER_SAMPLE_RATE;
    return true;
}

void AudioTrack_Destroy(AudioTrack *track) {
    free(track->samples);
    *track = (AudioTrack){NULL, 0, 0};
}
