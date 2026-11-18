#include "platform/decoder.h"
#include "tests/check.h"
#include <math.h>
#include <stdlib.h>

// The fixtures are 0.5 s of a 440 Hz sine at amplitude 0.5, mono, 44.1 kHz:
//   ffmpeg -f lavfi -i "sine=frequency=440:duration=0.5:sample_rate=44100"
//          -af volume=4.0 -ac 1 <out>
// (lavfi's sine generates 0.125, hence the x4.)
// Lossy codecs pad the stream and ring at the edges, so neither the exact
// length nor the exact peak survives a round trip -- an AAC peak overshoots
// by half. The RMS does survive, so that is what pins the level down, with
// the peak only kept inside a sane band.
static const float TONE_SECONDS = 0.5f;
static const float TONE_RMS = 0.3536f; // amplitude / sqrt(2)
static const float TONE_PEAK_LOW = 0.40f;
static const float TONE_PEAK_HIGH = 0.90f;

typedef struct {
    const char *name;
    const char *path;
} TrackCase;

static float peak_amplitude(const AudioTrack *track) {
    float peak = 0.0f;
    for (int i = 0; i < track->sampleCount; i++) {
        float magnitude = fabsf(track->samples[i]);
        if (magnitude > peak)
            peak = magnitude;
    }
    return peak;
}

static float root_mean_square(const AudioTrack *track) {
    double total = 0.0;
    for (int i = 0; i < track->sampleCount; i++)
        total += (double)track->samples[i] * track->samples[i];
    return (float)sqrt(total / track->sampleCount);
}

static int check_decoded_tone(const AudioTrack *track) {
    CHECK_AND_FAIL(track->samples != NULL);
    CHECK(track->sampleRate == DECODER_SAMPLE_RATE);

    // Encoder padding is tens of milliseconds, never a doubling.
    float seconds = (float)track->sampleCount / DECODER_SAMPLE_RATE;
    CHECK(seconds > TONE_SECONDS * 0.9f);
    CHECK(seconds < TONE_SECONDS * 1.3f);

    float peak = peak_amplitude(track);
    CHECK(peak > TONE_PEAK_LOW && peak < TONE_PEAK_HIGH);
    CHECK(fabsf(root_mean_square(track) - TONE_RMS) < 0.05f);
    return CHECK_RESULT();
}

static int should_decode_a_tone(const TrackCase *tc) {
    AudioTrack track;
    if (!Decoder_LoadTrack(tc->path, &track)) {
        CHECK_AND_FAIL(false);
        return CHECK_RESULT();
    }
    check_decoded_tone(&track);
    AudioTrack_Destroy(&track);
    return CHECK_RESULT();
}

static int should_reject(const TrackCase *tc) {
    AudioTrack track;
    CHECK(!Decoder_LoadTrack(tc->path, &track));
    CHECK(track.samples == NULL);
    CHECK(track.sampleCount == 0);
    CHECK(track.sampleRate == 0);
    return CHECK_RESULT();
}

// Destroying twice, or destroying what a failed load left behind, must not
// crash: main.c cleans up on every exit path.
static int should_survive_a_double_destroy(void) {
    AudioTrack track = {NULL, 0, 0};
    AudioTrack_Destroy(&track);
    AudioTrack_Destroy(&track);
    CHECK(track.samples == NULL);
    return CHECK_RESULT();
}

// The fixture carries an 8 x 4 cover in a known flat colour. Non-square on
// purpose: a square one would pass just as happily if width and height were
// read the wrong way round.
enum { COVER_WIDTH = 8, COVER_HEIGHT = 4 };
static const unsigned COVER_RED = 0x33, COVER_GREEN = 0x66, COVER_BLUE = 0xCC;

// JPEG is lossy and stores colour at half resolution, so a flat colour comes
// back near rather than exact. This is tight enough that channels swapped or
// the colour maths wrong could not slip through: red and blue are 0x99 apart.
enum { COVER_TOLERANCE = 12 };

static bool near_enough(unsigned actual, unsigned expected) {
    unsigned difference =
        actual > expected ? actual - expected : expected - actual;
    return difference <= COVER_TOLERANCE;
}

static int should_read_the_cover_art(void) {
    uint32_t *pixels = NULL;
    int width = 0, height = 0;
    CHECK_AND_FAIL(Decoder_LoadCover("tests/fixtures/tone440_cover.mp3",
                                     &pixels, &width, &height));
    CHECK_AND_FAIL(pixels != NULL);
    CHECK(width == COVER_WIDTH);
    CHECK(height == COVER_HEIGHT);

    for (int i = 0; i < width * height; i++) {
        CHECK_AND_FAIL(near_enough((pixels[i] >> 16) & 0xFFu, COVER_RED));
        CHECK_AND_FAIL(near_enough((pixels[i] >> 8) & 0xFFu, COVER_GREEN));
        CHECK_AND_FAIL(near_enough(pixels[i] & 0xFFu, COVER_BLUE));
    }

    free(pixels);
    return CHECK_RESULT();
}

// The other fixture's cover is 4:4:4 -- a colour sample per pixel rather
// than one per 2x2 block -- and is deliberately two flat halves meeting on a
// hard vertical edge at x = 8. That edge is what makes the test discriminate:
// reading the colour planes as if they were half-width would fetch column 6's
// colour for column 13, so the right-hand half would come out red. A flat
// cover converts identically whichever spread is assumed and would prove
// nothing.
//
// 16 x 8, so a swapped width and height is caught as well.
enum { WIDE_WIDTH = 16, WIDE_HEIGHT = 8, WIDE_SPLIT = 8 };
static const unsigned WARM_SIDE[3] = {0xCC, 0x33, 0x33};
static const unsigned COOL_SIDE[3] = {0x33, 0x33, 0xCC};

static int should_read_a_cover_with_a_colour_sample_per_pixel(void) {
    uint32_t *pixels = NULL;
    int width = 0, height = 0;
    CHECK_AND_FAIL(Decoder_LoadCover("tests/fixtures/tone440_cover444.mp3",
                                     &pixels, &width, &height));
    CHECK_AND_FAIL(pixels != NULL);
    CHECK_AND_FAIL(width == WIDE_WIDTH);
    CHECK_AND_FAIL(height == WIDE_HEIGHT);

    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            // One column either side of the edge is left out: the cosine
            // transform rings there however finely the colour is stored, so
            // asserting on it would measure JPEG rather than this code.
            if (x == WIDE_SPLIT - 1 || x == WIDE_SPLIT)
                continue;

            const unsigned *side = x < WIDE_SPLIT ? WARM_SIDE : COOL_SIDE;
            uint32_t colour = pixels[y * width + x];
            CHECK_AND_FAIL(near_enough((colour >> 16) & 0xFFu, side[0]));
            CHECK_AND_FAIL(near_enough((colour >> 8) & 0xFFu, side[1]));
            CHECK_AND_FAIL(near_enough(colour & 0xFFu, side[2]));
        }
    }

    free(pixels);
    return CHECK_RESULT();
}

// The same two-halved picture again, this time as a bare JPEG on its own --
// the shape mpd hands a cover over in, with no container around it to say
// what it is. The bytes are byte-for-byte the ones inside the fixture above.
static uint8_t *read_whole_file(const char *path, size_t *outSize) {
    FILE *file = fopen(path, "rb");
    if (file == NULL)
        return NULL;

    uint8_t *bytes = NULL;
    size_t size = 0;
    if (fseek(file, 0, SEEK_END) == 0) {
        long end = ftell(file);
        if (end > 0 && fseek(file, 0, SEEK_SET) == 0) {
            size = (size_t)end;
            bytes = malloc(size);
            if (bytes != NULL && fread(bytes, 1, size, file) != size) {
                free(bytes);
                bytes = NULL;
            }
        }
    }

    fclose(file);
    *outSize = bytes != NULL ? size : 0;
    return bytes;
}

static int should_decode_a_cover_handed_over_as_bytes(void) {
    size_t size = 0;
    uint8_t *bytes = read_whole_file("tests/fixtures/cover444.jpg", &size);
    CHECK_AND_FAIL(bytes != NULL);

    uint32_t *pixels = NULL;
    int width = 0, height = 0;
    bool decoded = Decoder_DecodeCover(bytes, size, &pixels, &width, &height);
    free(bytes);
    CHECK_AND_FAIL(decoded);
    CHECK_AND_FAIL(pixels != NULL);
    CHECK(width == WIDE_WIDTH);
    CHECK(height == WIDE_HEIGHT);

    // One pixel well inside each half is enough here: the conversion itself
    // is pinned down by the test above, and what this one is really asking is
    // whether a picture with no container around it decodes at all.
    uint32_t warm = pixels[2];
    uint32_t cool = pixels[WIDE_WIDTH - 3];
    CHECK(near_enough((warm >> 16) & 0xFFu, WARM_SIDE[0]));
    CHECK(near_enough(warm & 0xFFu, WARM_SIDE[2]));
    CHECK(near_enough((cool >> 16) & 0xFFu, COOL_SIDE[0]));
    CHECK(near_enough(cool & 0xFFu, COOL_SIDE[2]));

    free(pixels);
    return CHECK_RESULT();
}

typedef struct {
    const char *name;
    const uint8_t *bytes;
    size_t size;
} NotAPictureCase;

// Bytes that are not a picture must be refused, not guessed at. There is no
// quiet "no cover" case here: something told the caller there was a picture,
// so bytes that are not one mean a real disagreement worth printing.
static int
should_refuse_bytes_that_are_not_a_picture(const NotAPictureCase *tc) {
    uint32_t *pixels = (uint32_t *)1; // not NULL, so zeroing is observable
    int width = -1, height = -1;

    CHECK(!Decoder_DecodeCover(tc->bytes, tc->size, &pixels, &width, &height));
    CHECK(pixels == NULL);
    CHECK(width == 0);
    CHECK(height == 0);
    return CHECK_RESULT();
}

typedef struct {
    const char *name;
    const char *path;
} CoverlessCase;

// No cover is the ordinary case, not a failure: the outputs come back zeroed
// and the caller simply shows no picture.
static int should_report_no_cover(const CoverlessCase *tc) {
    uint32_t *pixels = (uint32_t *)1; // not NULL, so zeroing is observable
    int width = -1, height = -1;

    CHECK(!Decoder_LoadCover(tc->path, &pixels, &width, &height));
    CHECK(pixels == NULL);
    CHECK(width == 0);
    CHECK(height == 0);
    return CHECK_RESULT();
}

// The audio contract is untouched by any of this: a track with a cover still
// decodes to the same samples, and one without still decodes at all.
static int should_still_decode_the_audio_of_a_track_with_a_cover(void) {
    AudioTrack track;
    CHECK_AND_FAIL(
        Decoder_LoadTrack("tests/fixtures/tone440_cover.mp3", &track));
    CHECK(track.sampleRate == DECODER_SAMPLE_RATE);
    CHECK(track.sampleCount > 0);
    AudioTrack_Destroy(&track);
    return CHECK_RESULT();
}

int main(void) {
    static const TrackCase tones[] = {
        {"mp3", "tests/fixtures/tone440.mp3"},
        {"m4a (aac)", "tests/fixtures/tone440.m4a"},
    };
    static const TrackCase rejected[] = {
        {"missing file", "tests/fixtures/does-not-exist.mp3"},
        {"not audio at all", "tests/octahedron.obj"},
        {"a directory", "tests/fixtures"},
    };

    CHECK_EACH_CASE(tones, should_decode_a_tone);
    CHECK_EACH_CASE(rejected, should_reject);
    CHECK_RUN(should_survive_a_double_destroy);

    static const CoverlessCase coverless[] = {
        {"a track with no cover", "tests/fixtures/tone440.mp3"},
        {"a missing file", "tests/fixtures/does-not-exist.mp3"},
        {"a file that is not audio", "tests/octahedron.obj"},
    };
    CHECK_RUN(should_read_the_cover_art);
    CHECK_RUN(should_read_a_cover_with_a_colour_sample_per_pixel);
    CHECK_EACH_CASE(coverless, should_report_no_cover);
    CHECK_RUN(should_still_decode_the_audio_of_a_track_with_a_cover);

    // A JPEG's first bytes and a PNG's are the only thing saying what loose
    // bytes are, so the cases that matter are: the marker there but the rest
    // missing, a marker that is nearly right, and nothing at all.
    static const uint8_t TRUNCATED_JPEG[] = {0xFF, 0xD8, 0xFF, 0xE0, 0x00};
    static const uint8_t ALMOST_A_PNG[] = {0x89, 'P', 'N', 'F', 0x0D};
    static const uint8_t TEXT[] = "not a picture, just a sentence";
    static const uint8_t ONE_BYTE[] = {0xFF};
    static const NotAPictureCase notPictures[] = {
        {"a jpeg that stops after its marker", TRUNCATED_JPEG,
         sizeof TRUNCATED_JPEG},
        {"a signature that is nearly a png's", ALMOST_A_PNG,
         sizeof ALMOST_A_PNG},
        {"plain text", TEXT, sizeof TEXT - 1},
        {"too few bytes to tell", ONE_BYTE, sizeof ONE_BYTE},
        {"no bytes at all", TEXT, 0},
    };

    CHECK_RUN(should_decode_a_cover_handed_over_as_bytes);
    CHECK_EACH_CASE(notPictures, should_refuse_bytes_that_are_not_a_picture);
    return CHECK_RESULT();
}
