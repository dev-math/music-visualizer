#include "platform/decoder.h"
#include <assert.h>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/mathematics.h>
#include <libavutil/pixfmt.h>
#include <libswresample/swresample.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

// --- cover art --------------------------------------------------------
//
// A cover is a still picture ffmpeg has already decoded the container for:
// after avformat_find_stream_info it is waiting as `stream->attached_pic`,
// one packet needing no read loop. Turning its pixels into ours is our own
// arithmetic, which is why no scaling library is linked.

static unsigned clamp_channel(float value) {
    if (value <= 0.0f)
        return 0u;
    return value >= 255.0f ? 255u : (unsigned)(value + 0.5f);
}

static uint32_t packed(float r, float g, float b) {
    return (uint32_t)(clamp_channel(r) << 16 | clamp_channel(g) << 8 |
                      clamp_channel(b));
}

// JPEG colour is brightness plus two colour-difference channels, at full
// range (0..255 rather than broadcast's 16..235, which is what the J in
// YUVJ means). The coefficients are BT.601, the standard JPEG was defined
// against.
static uint32_t from_yuv(int y, int u, int v) {
    float brightness = (float)y;
    float blueDiff = (float)u - 128.0f;
    float redDiff = (float)v - 128.0f;
    return packed(brightness + 1.402f * redDiff,
                  brightness - 0.344136f * blueDiff - 0.714136f * redDiff,
                  brightness + 1.772f * blueDiff);
}

// How many pixels of the picture share one colour sample, as a shift: the
// eye notices detail in brightness far more than in colour, so an encoder
// may store the colour planes smaller than the brightness plane and the
// decoder has to divide its coordinates to match. 4:2:0 halves both
// directions (shift 1, 1) and 4:4:4 halves neither (0, 0) -- 4:4:4 is what
// an encoder asked for quality, or for a picture with hard colour edges,
// tends to produce, and it is common in the cover art of ripped albums.
typedef struct {
    int acrossShift, downShift;
} ChromaSpread;

static bool convert_yuv(const AVFrame *frame, ChromaSpread spread,
                        uint32_t *out) {
    if (frame->data[0] == NULL || frame->data[1] == NULL ||
        frame->data[2] == NULL)
        return false;

    for (int y = 0; y < frame->height; y++) {
        const uint8_t *bright = frame->data[0] + (size_t)y * frame->linesize[0];
        int colourRow = y >> spread.downShift;
        const uint8_t *blues =
            frame->data[1] + (size_t)colourRow * frame->linesize[1];
        const uint8_t *reds =
            frame->data[2] + (size_t)colourRow * frame->linesize[2];

        for (int x = 0; x < frame->width; x++) {
            int colourColumn = x >> spread.acrossShift;
            out[y * frame->width + x] =
                from_yuv(bright[x], blues[colourColumn], reds[colourColumn]);
        }
    }
    return true;
}

static bool convert_rgb24(const AVFrame *frame, uint32_t *out) {
    if (frame->data[0] == NULL)
        return false;

    for (int y = 0; y < frame->height; y++) {
        const uint8_t *row = frame->data[0] + (size_t)y * frame->linesize[0];
        for (int x = 0; x < frame->width; x++)
            out[y * frame->width + x] = (uint32_t)row[x * 3] << 16 |
                                        (uint32_t)row[x * 3 + 1] << 8 |
                                        (uint32_t)row[x * 3 + 2];
    }
    return true;
}

static bool convert_gray(const AVFrame *frame, uint32_t *out) {
    if (frame->data[0] == NULL)
        return false;

    for (int y = 0; y < frame->height; y++) {
        const uint8_t *row = frame->data[0] + (size_t)y * frame->linesize[0];
        for (int x = 0; x < frame->width; x++) {
            uint32_t level = row[x];
            out[y * frame->width + x] = level << 16 | level << 8 | level;
        }
    }
    return true;
}

// The formats covers actually come in: JPEG at either chroma resolution (by
// far the most of them), PNG, and the occasional greyscale. Anything else is
// refused out loud rather than guessed at -- a wrong guess here would show as
// a picture in the wrong colours, which is harder to understand than no
// picture at all.
//
// The J and non-J pairs are treated alike because this conversion is
// full-range either way: every cover met so far has been full-range, and a
// studio-range one would come out slightly flat rather than wrong.
static bool convert_frame(const char *filepath, const AVFrame *frame,
                          uint32_t *out) {
    switch (frame->format) {
    case AV_PIX_FMT_YUVJ420P:
    case AV_PIX_FMT_YUV420P:
        return convert_yuv(frame, (ChromaSpread){1, 1}, out);
    case AV_PIX_FMT_YUVJ444P:
    case AV_PIX_FMT_YUV444P:
        return convert_yuv(frame, (ChromaSpread){0, 0}, out);
    case AV_PIX_FMT_RGB24:
        return convert_rgb24(frame, out);
    case AV_PIX_FMT_GRAY8:
        return convert_gray(frame, out);
    default:
        fprintf(stderr,
                "ERROR: %s: cover art in an unsupported pixel format (%d)\n",
                filepath, frame->format);
        return false;
    }
}

// The stream a container keeps its cover in, or -1. The disposition flag is
// what separates a cover from a real video track: a music video would be a
// stream to decode continuously, a cover is one picture.
static int find_cover_stream(const AVFormatContext *format) {
    for (unsigned index = 0; index < format->nb_streams; index++) {
        const AVStream *stream = format->streams[index];
        if ((stream->disposition & AV_DISPOSITION_ATTACHED_PIC) != 0 &&
            stream->attached_pic.size > 0)
            return (int)index;
    }
    return -1;
}

// One still picture out of one packet, which is all a cover ever is: a
// complete JPEG or PNG, whether it came out of a song file or off a socket.
// `params` is what the container knew about the stream, and NULL when there
// was no container -- the image codecs read their own size and format out of
// the bitstream either way. `source` only names the thing in the messages.
static bool decode_picture(const char *source, const AVCodec *codec,
                           const AVCodecParameters *params,
                           const AVPacket *packet, uint32_t **outPixels,
                           int *outWidth, int *outHeight) {
    AVCodecContext *context = avcodec_alloc_context3(codec);
    AVFrame *frame = av_frame_alloc();
    bool decoded = false;

    if (context != NULL && frame != NULL &&
        (params == NULL ||
         avcodec_parameters_to_context(context, params) >= 0) &&
        avcodec_open2(context, codec, NULL) >= 0 &&
        avcodec_send_packet(context, packet) >= 0 &&
        avcodec_receive_frame(context, frame) >= 0 && frame->width > 0 &&
        frame->height > 0) {
        uint32_t *pixels = calloc((size_t)frame->width * (size_t)frame->height,
                                  sizeof *pixels);
        if (pixels != NULL && convert_frame(source, frame, pixels)) {
            *outPixels = pixels;
            *outWidth = frame->width;
            *outHeight = frame->height;
            decoded = true;
        } else {
            free(pixels);
        }
    }

    av_frame_free(&frame);
    avcodec_free_context(&context);
    if (!decoded)
        fprintf(stderr, "ERROR: %s: cannot decode the cover art\n", source);
    return decoded;
}

static bool decode_cover(const char *filepath, AVStream *stream,
                         uint32_t **outPixels, int *outWidth, int *outHeight) {
    const AVCodec *codec = avcodec_find_decoder(stream->codecpar->codec_id);
    if (codec == NULL)
        return report(filepath, "has cover art in an unknown format in", 0),
               false;

    return decode_picture(filepath, codec, stream->codecpar,
                          &stream->attached_pic, outPixels, outWidth,
                          outHeight);
}

bool Decoder_LoadCover(const char *filepath, uint32_t **outPixels,
                       int *outWidth, int *outHeight) {
    *outPixels = NULL;
    *outWidth = 0;
    *outHeight = 0;

    AVFormatContext *format = NULL;
    if (avformat_open_input(&format, filepath, NULL, NULL) < 0)
        return false;

    bool loaded = false;
    if (avformat_find_stream_info(format, NULL) >= 0) {
        int index = find_cover_stream(format);
        // No cover is the ordinary case and not worth a word.
        if (index >= 0)
            loaded = decode_cover(filepath, format->streams[index], outPixels,
                                  outWidth, outHeight);
    }

    avformat_close_input(&format);
    return loaded;
}

// Loose bytes have no container to say what they are, so the first of them
// have to: a JPEG opens with the start-of-image marker and a PNG with its
// signature. Anything else is refused rather than handed to a decoder picked
// by guesswork -- these two are what MPD's `readpicture` serves, because they
// are what music files embed.
static const AVCodec *picture_codec(const uint8_t *bytes, size_t size) {
    static const uint8_t JPEG_MARKER[] = {0xFF, 0xD8, 0xFF};
    static const uint8_t PNG_SIGNATURE[] = {0x89, 'P', 'N', 'G'};

    if (size >= sizeof JPEG_MARKER &&
        memcmp(bytes, JPEG_MARKER, sizeof JPEG_MARKER) == 0)
        return avcodec_find_decoder(AV_CODEC_ID_MJPEG);
    if (size >= sizeof PNG_SIGNATURE &&
        memcmp(bytes, PNG_SIGNATURE, sizeof PNG_SIGNATURE) == 0)
        return avcodec_find_decoder(AV_CODEC_ID_PNG);
    return NULL;
}

bool Decoder_DecodeCover(const uint8_t *bytes, size_t size,
                         uint32_t **outPixels, int *outWidth, int *outHeight) {
    assert(bytes != NULL && outPixels != NULL && outWidth != NULL &&
           outHeight != NULL);

    *outPixels = NULL;
    *outWidth = 0;
    *outHeight = 0;

    if (size > INT_MAX) {
        fprintf(stderr,
                "ERROR: a %zu byte cover is larger than a packet can "
                "hold\n",
                size);
        return false;
    }

    const AVCodec *codec = picture_codec(bytes, size);
    if (codec == NULL) {
        fprintf(stderr,
                "ERROR: those %zu bytes are not a picture this program "
                "reads\n",
                size);
        return false;
    }

    // av_new_packet rather than a packet pointed straight at the bytes: the
    // decoders read a little past the end of a buffer on purpose (it lets
    // them avoid a bounds check per byte), so the packet has to be one
    // ffmpeg padded itself.
    AVPacket *packet = av_packet_alloc();
    if (packet == NULL || av_new_packet(packet, (int)size) < 0) {
        av_packet_free(&packet);
        fprintf(stderr, "ERROR: out of memory for a %zu byte cover\n", size);
        return false;
    }
    memcpy(packet->data, bytes, size);

    bool decoded = decode_picture("the cover art mpd sent", codec, NULL, packet,
                                  outPixels, outWidth, outHeight);
    av_packet_free(&packet);
    return decoded;
}

void AudioTrack_Destroy(AudioTrack *track) {
    free(track->samples);
    *track = (AudioTrack){NULL, 0, 0};
}
