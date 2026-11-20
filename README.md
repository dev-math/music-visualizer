# <name>

This is a music visualization tool, inspired by Milkdrop.
Made for a grade project at my bachelor class about Computer Graphics

<!-- Screenshots -->

## Three ways to run it

```sh
visualizer [track.mp3]                  # play a track and watch it
visualizer --mpd                        # follow whatever mpd is playing
visualizer track.mp3 --render out.mp4   # write a video instead of a window
```

| Flag | What it does |
|---|---|
| *(positional)* | The track to play and measure. Without one the visuals still run, on a built-in idle pulse. |
| `--model file.obj` | Shows that mesh instead of picking presets: the one case where you say what you want to look at. |
| `--seed N` | Fixes which presets come up and in what order, so a run (or a render) can be repeated exactly. |
| `--mpd` | Takes the music from [mpd](https://www.musicpd.org/) instead of playing it. `MPD_HOST` and `MPD_PORT` say where (default `127.0.0.1:6600`), the same variables every other mpd client uses. |
| `--fifo PIPE` | The named pipe mpd's `fifo` output writes the sound it is playing into. Only means something with `--mpd`, and defaults to `$XDG_RUNTIME_DIR/mpd-fifo/mpd.fifo` — the path the dev-container recipe below configures. No music library is needed, or wanted: the sound and the cover both come from mpd. |
| `--render out.mp4` | Renders every frame to a video with the track's audio muxed in, as fast as the machine manages, with no window and no audio device. Needs a track. |

Without `--model` it behaves like Milkdrop: a **preset** is picked at random, held for
about 25 seconds, and then swapped for another one **on the next beat**, so the change lands
with the music.

The window takes four keys. They work the same whether a track is playing or mpd is being
followed; a `--render` opens no window, so it has none of them.

| Key | What it does |
|---|---|
| `N` | Next preset, now, without waiting out the hold or the next beat. |
| `W` | Wireframe on and off: outlines instead of filled faces, which is how you see what a scene is actually made of. |
| `C` | The album-cover backdrop off and on. It fills the frame behind the scene, so it is the one effect that can hide what you are trying to look at. |
| `Esc` | Quits, the same as closing the window. |

**Playing** and **rendering** both end when the music ends. **Following** does not: mpd being
stopped, paused, unreachable or playing a stream that cannot be decoded all fall back to the
idle animation, and the connection is retried — a visualiser that quit because the player was
paused would be useless. `Escape` or closing the window ends it.

Following reaches mpd two ways at once, and **opens no song file at all**. Its socket is read
four times a second for `status` and `currentsong` — which song is playing, and the bytes of
its cover art. Its `fifo` audio output carries the samples it is sending to the speakers, and
that pipe is drained **every frame**: it holds about a third of a second, so looking only four
times a second would show the sound late and, on a slow frame, lose the part that did not fit.
mpd makes the sound; this program never opens an audio device in that mode.

Taking the sound from the pipe rather than from the file is what frees this from the music
library. A song change costs nothing — there is no decode, no track held in memory and no
hitch on a large file — and seeking, crossfading and skipping need no handling whatsoever,
because a pipe has no cursor to keep in step with. What arrives is what is being played, so a
seek simply sounds different the next frame. Radio streams, formats this program cannot decode
and files it cannot even reach all look the same through a pipe.

Nothing arriving for half a second is taken as silence and falls back to the idle animation,
which covers pausing, stopping and mpd going away with one rule. Falling behind is handled by
skipping rather than catching up: analysing a backlog of windows costs more than the frame it
was meant to serve, and the newest sound is the one worth showing.

The cover art does not come from the file either. mpd reads the picture out of the song itself
and hands over its bytes on request, so a song change asks mpd for the cover.

Following mpd from the dev container needs two things, and a music mount is not one of them.
`--network=host`, because mpd listens on `127.0.0.1` and a container's loopback is its own; and
the directory holding mpd's fifo bind-mounted, because a pipe is a file. Neither belongs in this
repo. Put what applies to you everywhere in your personal devcontainer config, and what applies
only to this checkout in `.devcontainer/local/extra.json` (gitignored, same shape, merged last
so it wins):

```json
{
  "runArgs": ["--network=host"],
  "mounts": [
    "source=${localEnv:XDG_RUNTIME_DIR}/mpd-fifo,target=/tmp/xdg/mpd-fifo,type=bind"
  ]
}
```

The *directory* is mounted, not the pipe inside it, so mpd recreating the pipe does not leave a
stale mount behind. Then `make dev-rebuild` — podman will not add a network to a running
container in `pasta` mode, so it has to be there when the container is created.

mpd has to be told to write that pipe, which is one output block in its own `mpd.conf` beside
whatever it already plays through — mpd runs every output at once, so this does not disturb
playback:

```
audio_output {
    type "fifo"
    name "visualizer"
    path "/run/user/1000/mpd-fifo/mpd.fifo"
    format "44100:16:2"
}
```

The format is pinned because raw samples carry no header to learn it from, and it is the one
this program reads. `mpc outputs` should then list `visualizer` as enabled. Rendering needs the `ffmpeg` binary, which lives in the `dev`
image — after pulling a change that adds it, `make dev-rebuild` once.

## How to run

Host requirements: podman and [mise](https://mise.jdx.dev). Everything else (gcc, SDL3, clang-format) lives in the container.

Install the pinned host tools (devcontainer CLI, jq) from `mise.toml` (it also pins watchexec, which the dev container installs on creation for `make run watch`):
```sh
mise install
```

Dev container (the host Wayland and PulseAudio sockets are mounted, so SDL3 windows and audio work; mise is installed inside, with its tools cached in the `mise-data-volume` volume):
```sh
make dev-up      # create or start the container
make dev-shell   # bash inside it
make dev-down    # stop it (kept for a fast restart)
make dev-rebuild # recreate after changing devcontainer.json, personal config or Containerfile (slow, ~3 min)
```

Personal additions (extra mounts, env, `postStartCommand`) can go in `~/.config/devcontainer/personal.json` (override with `DEVCONTAINER_PERSONAL=...`). It is deep-merged into the project config, with arrays concatenated, into the gitignored `.devcontainer/local/devcontainer.json`. If the file doesn't exist, the project config is used as is.

Make targets:
| Target | What it does |
|---|---|
| `make dev-up` / `dev-shell` / `dev-down` / `dev-rebuild` | Dev container lifecycle (host) |
| `make` | Debug build with ASan/UBSan → `build/debug/visualizer` |
| `make run` | Debug build and run (`MUSIC=path/to/track.m4a` picks the music). Shows the rotating presets; `MODEL=path/to.obj` swaps all of them for that one mesh |
| `make run watch` | Rebuild and relaunch on `.c`/`.h` changes |
| `make test` | Build and run every `*_test.c` (unit tests next to the code in each module folder, higher-level tests in `tests/`) |
| `make test IMAGES=1` | Same, and the draw tests also write each case as a scaled-up image to `build/images/*.ppm` (failing cases prefixed `FAIL-`) |
| `make bench` | Build the `*_benchmark_test.c` files like the release (`-O2`, no asserts or sanitizers) and print timings per scenario (`BENCH_PIXELS=` sets the work per scenario, default 10M pixels) |
| `make flamegraph` | Record the benchmarks with uftrace and render `build/flame/*.svg` flame graphs with inferno (open in a browser; tracing inflates tiny functions, so use `make bench` for timings) |
| `make format` | Apply clang-format (also runs automatically before `make`, `make run` and `make test`) |
| `make ci` | Format check + `-Werror` build + tests (what the pre-commit hook runs) |
| `make release` | Optimized build → `build/release/visualizer` |
| `make image` | Distroless runtime image `cg-visualizer` (run on the host) |
| `make clean` | Remove `build/` |

Pre-commit CI, activated once per clone with `git config core.hooksPath .githooks`: every commit runs `make ci` in a clean container against the **staged** files, and a failure blocks the commit.

## Architecture

### Context

The visualizer is one program a listener runs from a terminal. It reads a mesh from disk,
will read music next, and hands finished frames to the desktop through SDL3. Nothing else
is involved: there is no server, no GPU API and no engine.

```mermaid
flowchart TB
    listener["<b>Listener</b><br/><i>[person]</i><br/>runs the program, presses N, W, C and Esc"]
    obj[("<b>Wavefront OBJ file</b><br/><i>[file]</i><br/>the mesh to show")]
    music[("<b>Music</b><br/><i>[mp3 / m4a / wav]</i><br/>drives the animation")]
    app["<b>Visualizer</b><br/><i>[C17 program]</i><br/>rasterises every frame itself:<br/>no OpenGL, no engine"]
    desktop["<b>Desktop</b><br/><i>[Wayland/X11 + PulseAudio, via SDL3]</i><br/>window, keyboard and audio devices"]

    listener -->|"starts, with a model path"| app
    obj -->|"parsed once at startup"| app
    music -->|"decoded once, analysed per frame"| app
    app -->|"a window and a frame of pixels"| desktop
    desktop -->|"shows the window, reports keys"| listener
```

### Containers (modules)

Each module is a folder with one public header per concept. An arrow means "includes a
header of": there are no cycles, and no module ever includes a header from a module above
it. SDL3 is reachable from exactly one translation unit.

```mermaid
flowchart TB
    subgraph visualizer["Visualizer"]
        direction TB
        main["<b>main.c</b><br/><i>[wiring]</i><br/>arguments, lifetimes, which source and sink"]
        appmod["<b>app/</b><br/><i>[show · follow · render]</i><br/>the frame loop, and where frames come from and go"]
        scenesmod["<b>scenes/</b><br/><i>[registry · waves · surfaces · tunnels · sparks · solids]</i><br/>the presets, and the only file that names them"]
        core["<b>core/</b><br/><i>[scene · pipeline · plugin · features]</i><br/>scene tree, frame order, plugin contract, FFT"]
        effects["<b>effects/</b><br/><i>[feedback · blur · palette]</i><br/>the Milkdrop pass over the previous frame"]
        draw["<b>draw/</b><br/><i>[framebuffer · raster · ppm]</i><br/>pixels, z-buffer, lines, triangles, PPM out"]
        mesh["<b>mesh/</b><br/><i>[model]</i><br/>Wavefront OBJ, fit to the unit box"]
        mathmod["<b>math/</b><br/><i>[vector · mat4]</i><br/>Vector2, Vector3f, 4x4 transforms"]
        platform["<b>platform/</b><br/><i>[window · clock · decoder · speaker · mpd · encoder]</i><br/>window, input, time, decoding, playback, mpd, video out"]
    end
    sdl["<b>SDL3</b><br/><i>[external]</i><br/>window, events, audio out only"]
    ffmpeg["<b>ffmpeg</b><br/><i>[external]</i><br/>decoding mp3/m4a, and encoding the video"]
    mpd["<b>mpd</b><br/><i>[external]</i><br/>what is playing, over its own socket"]

    main --> appmod
    main --> scenesmod
    appmod --> core
    appmod --> platform
    scenesmod --> core
    main --> core
    main --> draw
    main --> mesh
    main --> platform
    main --> effects
    effects --> core
    effects --> draw
    core --> draw
    core --> mesh
    core --> mathmod
    draw --> mathmod
    mesh --> mathmod
    platform --> sdl
    platform --> ffmpeg
    platform --> mpd
```

**`math/`** owns the vocabulary every other module speaks in: `Vector2` and `Vector3f` in
`math/vector.h`, and the 4x4 `Mat4` with its scale, translation, rotation and perspective
constructors in `math/mat4.h`. It depends on nothing, not even on the idea of a screen.

**`platform/`** is the only door to the outside world. `window.c` opens the window, presents
a frame and reports the four keys the app understands; `speaker.c` plays a track and says how
far playback has got; `clock.c` returns monotonic seconds; `decoder.c` turns an mp3 or m4a
into samples with ffmpeg; `mpd.c` asks mpd what is playing over a socket and `mpd_picture.c`
asks it for the cover art, which is the one reply that is bytes rather than text;
`stream.c` reads the sound itself out of the named pipe mpd writes it to, which is the one
audio source with no file and no cursor behind it; `encoder.c` hands
frames to an ffmpeg child process to be encoded as a video. The two SDL files are the only
ones that include an SDL header, and `decoder.c` and `encoder.c` are the only ones that
mention ffmpeg — both libraries stop at this folder.
Platform deliberately does *not* know what a framebuffer is: a frame reaches `Window_Present`
as a raw span of `0x00RRGGBB` pixels, which is why the whole rest of the program builds and
runs in the test binaries with no SDL linked at all. The decoder is split from the speaker
for the same reason: decoding is testable, so it stays on the SDL-free side of the line.

**`draw/`** is the rasteriser: a framebuffer with a colour and a depth per pixel, Bresenham
lines, scanline and barycentric triangle fills, and a PPM writer for inspecting a frame
without a window. It knows about pixels and depth, never about meshes, cameras or windows.

**`mesh/`** parses Wavefront OBJ files into vertices and triangles and fits a model into
`[-1, 1]^3` so any model in any unit can face the same camera. It is pure data handling: it
draws nothing.

**`core/`** holds the composable primitives. `features.c` is pure arithmetic over a window of
samples — FFT, band energies, beat detection — with no file, device or library behind it, so
every claim about it is unit-testable against a synthetic signal. `scene.c` is the scene tree
described below. `plugin.c` is the extension contract and the chain that runs it. `pipeline.c`
orders the stages of a frame and owns the two framebuffers the feedback loop needs — it knows
how a frame is assembled, but not what the effects in it are.

**`effects/`** is the Milkdrop pass: each effect is a plugin, and the frame is built by
running them over the previous frame before the scene is drawn on top. It depends on `core`
for the contract and `draw` for the pixels; nothing depends on it except `main.c`, which is
where the chain is chosen.

**`scenes/`** is the content: eleven presets, each a scene tree with its bindings and the
motion it asks of the effect chain. `registry.c` is the only file that names them, exactly as
`effects/registry.c` is the only file that names the effects, so `core/` and `app/` are handed
a table of `ScenePreset` and never learn what is in it. The presets are grouped by technique
rather than one file each -- `waves.c` draws the sound as a line, `surfaces.c` deforms
geometry, `tunnels.c` leans on the feedback loop, `sparks.c` draws points additively,
`solids.c` carries a mesh of its own --
because presets of a kind share their helpers.

**`app/`** is the frame loop and the three ways of driving it. There is one loop, in
`show.c`, and what differs between the modes is only **where a frame's time and audio come
from** and **where the finished frame goes** — so those are the two things the module names:

```c
typedef struct {   // where a frame's time and audio come from
    const char *name;
    bool (*Next)(void *state, FrameParams *outParams);  // false = the music ran out
    void *state;
} FrameSource;

typedef struct {   // where the finished frame goes
    const char *name;
    bool (*Present)(void *state, const Framebuffer *fb,
                    const FrameParams *params, ShowInput *outInput);
    void *state;
} FrameSink;
```

`Show_Run` asks the source for a frame's worth of numbers, renders it through the pipeline
and hands it to the sink, which reports back what the viewer did (`quit`, a wireframe
toggle, a preset change, a cover toggle). Running out of music ends the show and is *not*
a failure; a sink that breaks — a dead pipe — is. `follow.c` is the mpd source, `render.c`
is the fixed-rate source and the video sink, and the two that need SDL (playing a track
through the speaker, and the window) stay in `main.c`. `FrameClock` lives here too, so every
source quantises time to `SHOW_FPS` the same way.

**`main.c`** holds no graphics at all: it reads the arguments, decides which source and sink
the mode calls for, creates the model, the pipeline, the window or the encoder, and destroys
everything in order.

### The scene primitive

A scene is a **tree of nodes**, and it is data: the caller owns every node and every binding,
normally as static arrays, so `core/scene.c` allocates nothing and frees nothing. Rendering
never writes to a node, which is what lets a whole scene be declared `static const`.

A node carries a resting pose (position, rotation, scale), optional content, and children.
Each node's transform is multiplied into its parent's, so **driving a parent moves everything
beneath it** — that is what makes the primitive compose rather than just hold a list:

```
root  (leans with the mids)
├─ mesh     SCENE_NODE_MODEL    - the OBJ file, swelling with the bass
└─ ring     SCENE_NODE_SURFACE  - a function, turning against the mids
```

Three kinds of node exist. `SCENE_NODE_GROUP` has no geometry of its own and is there purely
for the transform its children inherit. `SCENE_NODE_MODEL` draws a mesh from the OBJ loader.
`SCENE_NODE_SURFACE` holds a **function instead of geometry** — `Vector3f (*)(float u, float
v, const FrameParams *)`, evaluated over a `columns x rows` grid and emitted straight to the
rasteriser as two triangles per cell, with no mesh in between and no allocation. Because the
frame's parameters are in scope, the shape itself can move: the ring in the demo scene is a
cylinder whose radius ripples with the bass.

### Binding the music to the scene

Audio reaches the scene as **data, not code**. A node holds a table of bindings, each one
wiring a number the analysis produces to a parameter of that node:

```c
value = offset + gain * source
```

```c
static const SceneBinding MESH_BINDINGS[] = {
    {SCENE_SOURCE_BASS,    SCENE_TARGET_SCALE_XYZ,  0.5f, 0.9f},
    {SCENE_SOURCE_BEAT,    SCENE_TARGET_POSITION_Y, 0.25f, 0.0f},
    {SCENE_SOURCE_SECONDS, SCENE_TARGET_ROTATION_Y, 0.6f, 0.0f},
};
```

The sources are `SECONDS`, `BASS`, `MID`, `TREBLE`, `BEAT` (1 on the window a beat starts) and
`BEAT_STRENGTH`; the targets are the scale, rotation and position axes. Bindings are applied
in order over the resting pose, so a later one wins, and retuning the look means editing a
table. The camera is driven by the same kind of table through `SceneCameraBinding`, with its
own targets (distance, tilt, field of view), so the bass can pull the camera back and a beat
widen the lens.

When a table cannot express something, a node can set an `Animate` callback instead. It runs
after the bindings and sees what they wrote, so it extends them rather than fighting them.

### What a preset is

A preset is a **look with a name on it**: the scene tree, the camera, and the motion the
effect chain should apply. That last part matters, because a Milkdrop preset is as much
about how the frame moves as about what is drawn on it.

```c
typedef struct {
    float zoomRate;     // of the frame pushed outward per frame
    float spin;         // radians per frame about the pivot
    float pivotX, pivotY;  // 0 is the middle, -1 and 1 the edges
    float driftX, driftY;  // constant pan, in fractions of the frame
    float fade;         // brightness lost per frame
    int   blurPasses;   // 0 sharp, 1 soft, 2 softer
    float paletteDrift; // hue turns per second between beats
    float audioGain;    // how hard the music modulates the motion
} VisualKnobs;
```

The names are Geiss's, but these are **amounts rather than absolutes**, so an all-zero
struct means "leave the frame alone" -- Milkdrop's `zoom` is `1 + zoomRate` and its `decay`
is `1 - fade`. A C struct gets zero-initialised in a dozen places, and a zero that meant "a
zoom of 0" would collapse the frame to a point; a zero that means "no zoom" cannot.

The presets answer to the categories of the projectM
[cream-of-the-crop](https://github.com/projectM-visualizer/presets-cream-of-the-crop)
collection, one each, built with the technique described in Geiss's
[preset authoring guide](https://www.geisswerks.com/milkdrop/milkdrop_preset_authoring.html).
**None of them is a port of a particular `.milk` file**: a Milkdrop preset is a parameter
header plus per-frame equations plus HLSL warp and composite shaders, and this program has
no equivalent for the shaders. What carries over is the parameter header, which maps almost
one-to-one onto the knobs above, and the idea of each family.

| Preset | Category | What it is |
|---|---|---|
| `ribbon` | Waveform | The sound above, its spectrum below, drawn additively |
| `ring` | Dancer | The waveform wrapped round a circle that breathes with the bass |
| `lissajous` | Drawing | A slow figure the sound nudges, left to pile up over a long trail |
| `dome` | Geometric | A faceted hemisphere the bass inflates |
| `ripples` | Reaction | A sheet of standing waves, one per band, crossing each other |
| `spiral` | Hypnotic | A small ring the zoom pulls into an endless tunnel |
| `nest` | Fractal | One outline, zoomed hard enough that its own copies nest inside it |
| `motes` | Particles | A field of dots that rise, wrap round, and are shoved by the sound |
| `twinkle` | Sparkle | Points placed by the spectrum, so each twinkles with its own band |
| `rays` | Supernova | Rays from the middle, each as long as the sound under it |
| `octahedron` | Solid | A lit solid turning on two axes, inflated by the bass |

Two primitives exist for them. A **waveform node** (`SCENE_NODE_WAVEFORM`) walks the window
of samples, or the spectrum, through a function of the caller's choosing -- so the same node
kind draws a strip across the screen, a ring, or a field of particles -- and draws it as a
line strip or as dots, replacing the pixels or adding light into them. And the rasteriser
can **add** rather than replace (`DRAW_ADD`), saturating at white, which is Milkdrop's
additive mode and what the Sparkle, Supernova and Particles families are made of.

Unlike geometry, a waveform is *meant* to leave the frame, so its lines are clipped rather
than dropped. Triangles still have to stay inside it; see the known gaps at the end.

### Blackboxes

Types that own a resource are opaque. `Framebuffer` is a forward-declared handle in
`draw/framebuffer.h`; its layout lives in `draw/framebuffer_internal.h`, which only the draw
module includes. Outside code reads it through `Framebuffer_Width`, `Framebuffer_Height` and
`Framebuffer_Pixels`, so the representation (a second depth plane, a tiled layout, two
buffers for feedback effects) can change without touching anyone else — while the per-pixel
loops inside `draw/` still reach the arrays directly and pay nothing for the boundary.

Plain value types stay transparent, by design: `Color`, `Pixel`, `Vector3f`, `Mat4`, `Vertex`
and `Model` are data, not resources, and hiding them behind accessors would only add noise to
the inner loops. The rule is "a handle you must destroy is a blackbox; a struct you can copy
is a value".

### Extending it: plugins

Visual behaviour grows by *addition*. The core owns a descriptor; anything that wants to take
part fills one in and hands it over:

```c
typedef struct {
    const char *name;
    void *(*Create)(int width, int height);   // its own state, or NULL on failure
    void (*Render)(void *state, Framebuffer *fb, const FrameContext *frame);
    void (*Destroy)(void *state);
} Plugin;
```

`PluginChain` holds one state per plugin and runs them in order, each seeing what the one
before wrote. A plugin's state type is its own business — the core only ever holds the
`void *` it was given back — and `core/plugin.c` includes no effect header. The one file that
names the concrete effects is `effects/registry.c`, which hands the core an array of
descriptors:

```c
const Plugin *const *Effects_Default(int *outCount);   // feedback, blur, palette
```

So a new effect is a new file plus one line in that registry, with nothing to change in the
layers below. Dependencies point inward: plugins are invited into our world rather than us
reaching into theirs. Registration is static at build time — one array, no `dlopen` — which
keeps the sanitiser build, the tests and the distroless image exactly as they were; the
descriptor is shaped so runtime loading could be added later without touching the plugins.

`FrameContext` is what a plugin is told: the frame's `FrameParams` (time, audio, wireframe)
and `previous`, the framebuffer holding the last frame. That is the whole interface, and it is
why an effect can be tested on its own by handing it two framebuffers and a struct.

### Module APIs

| Module | Public header | What it exposes |
|---|---|---|
| math | `math/vector.h` | `Vector2`, `Vector3f` |
| math | `math/mat4.h` | `Mat4`, `Mat4_Identity/Scale/Translation/RotationX/Y/Z/Perspective`, `Mat4_Multiply`, `Mat4_TransformPoint` |
| platform | `platform/window.h` | `Window_Open`, `Window_Present`, `Window_PollEvent`, `Window_Close`, `WindowEvent` |
| platform | `platform/clock.h` | `Clock_Seconds` |
| platform | `platform/stream.h` | `Stream` (opaque), `STREAM_CAPACITY`, `STREAM_MAX_BLOCKS`, `STREAM_MAX_BLOCK`, `Stream_Open`, `Stream_Drain`, `Stream_Close` |
| platform | `platform/decoder.h` | `AudioTrack`, `DECODER_SAMPLE_RATE`, `Decoder_LoadTrack`, `Decoder_LoadCover`, `Decoder_DecodeCover`, `AudioTrack_Destroy` |
| platform | `platform/speaker.h` | `Speaker_Open`, `Speaker_Feed`, `Speaker_PlayedSamples`, `Speaker_Close` |
| platform | `platform/mpd.h` | `MpdState`, `MpdStatus`, `MpdPicture`, `MpdPictureHeader`, `MPD_PATH_MAX`, `MPD_PICTURE_MAX`, `Mpd` (opaque), `Mpd_Connect`, `Mpd_Poll`, `Mpd_Close`, `Mpd_ParseStatus`, `Mpd_ReadPicture`, `Mpd_ParsePictureHeader` |
| platform | `platform/encoder.h` | `Encoder` (opaque), `Encoder_Open`, `Encoder_WriteFrame`, `Encoder_Close` |
| draw | `draw/framebuffer.h` | `Color`, `Pixel`, `BLACK`, `Framebuffer` (opaque), `Framebuffer_Create/Destroy/Clear/PutPixel/PutPixelDepth/Width/Height/Pixels/CopyFrom` |
| draw | `draw/raster.h` | `Vertex`, `Draw_Line`, `Draw_TrianglePerimeter`, `Draw_FilledTriangle`, `Draw_FilledTriangleDepth` |
| draw | `draw/ppm.h` | `PPM_Write` |
| mesh | `mesh/model.h` | `Model`, `Face`, `FaceEdge`, `Model_ParseWavefrontObj`, `Model_FitToUnitBox`, `Model_Destroy` |
| core | `core/features.h` | `AudioFeatures`, `FeatureTracker`, `FEATURES_WINDOW`, `FeatureTracker_Init/Update`, `FeatureTracker_UpdateWindows`, `FeatureTracker_Advance`, `Features_Spectrum`, `Features_Idle` |
| core | `core/scene.h` | `SceneNode`, `ScenePose`, `SceneBinding`, `SceneCamera`, `FrameParams`, `SurfaceFunction`, `SceneNode_Pose`, `ScenePose_Transform`, `Scene_Render`, `SceneCamera_ViewProjection` |
| core | `core/plugin.h` | `Plugin`, `FrameContext`, `PluginChain`, `PluginChain_Create/Render/Destroy` |
| core | `core/pipeline.h` | `Pipeline`, `Pipeline_Create` (effects plus an optional overlay that is never fed back), `Pipeline_RenderFrame`, `Pipeline_Destroy` |
| effects | `effects/feedback.h` | `FeedbackWarp`, `Feedback_Sample`, `Feedback_Apply`, `Feedback_WarpFor`, `Feedback_Plugin` |
| effects | `effects/blur.h` | `Blur_Apply`, `Blur_Plugin` |
| effects | `effects/sprite.h` | `SPRITE_OPACITY`, `SpritePlacement`, `Sprite_PlacementFor`, `Sprite_Apply`, `Sprite_Plugin` |
| effects | `effects/palette.h` | `PALETTE_STEPS`, `Palette_Map`, `Palette_Advance`, `Palette_Plugin` |
| effects | `effects/registry.h` | `Effects_Default`, `Effects_Overlay` |
| app | `app/show.h` | `SHOW_FPS`, `FrameClock`, `FrameClock_Start/Advance`, `FrameSource`, `FrameSink`, `ShowInput`, `Show_Run` |
| app | `app/follow.h` | `Follow` (opaque), `Follow_Create`, `Follow_Source`, `Follow_Destroy`, `Follow_ResolvePath` |
| app | `app/render.h` | `RenderSource`, `RenderSink`, `RenderSource_Init`, `RenderSink_Init`, `Render_FramesFrom`, `Render_FramesTo` |

Unit tests sit next to the code they cover (`draw/raster_test.c`, `math/mat4_test.c`, …);
`tests/` holds the harness `check.h`, fixtures and end-to-end tests. Every test binary links
all modules except `main.c`, `platform/window.c` and `platform/speaker.c`, so the suite runs
headless and silent.

## How does it work?

The visualizer draws every frame itself, pixel by pixel, without OpenGL.

1. **Framebuffer** (`draw/framebuffer.c`): represent our canvas, the image being drawn, a flat array of `width × height` 32-bit colors in row-major order. Drawing code writes pixels into it with `Framebuffer_PutPixel`.
The canvas representation start at (0,0) at goes to top-left to bottom-right (x,y).

2. **PPM output** (`draw/ppm.c`): saves a framebuffer as a `.ppm` image file, to inspect a frame without a window.

3. **Line drawing** (`draw/raster.c`): `Draw_Line` draws a straight line between two pixels with Bresenham's algorithm, stepping one pixel at a time along the longer axis using only integers. `Draw_TrianglePerimeter` outlines a triangle with three of them.

4. **Triangle filling** (`draw/raster.c`): `Draw_FilledTriangle` fills a triangle by scanlines. `Draw_FilledTriangleDepth` fills it with the z-buffer on: it walks the triangle's bounding box, keeps the pixels whose barycentric coordinates are all positive, and interpolates each pixel's depth *and its brightness* from the three corners. Clamping that bounding box to the frame is all the clipping a bounding-box rasteriser needs, so a triangle may hang off any edge and only its visible part is drawn — no new corners, nothing to interpolate along a cut.

5. **Z-buffer** (`draw/framebuffer.c`): the framebuffer stores a depth next to every pixel. `Framebuffer_PutPixelDepth` writes a pixel only when it is nearer than whatever is already there, so faces can be drawn in any order and the nearest one survives. `Framebuffer_Clear` resets colours and depths once per frame.

6. **Meshes** (`mesh/model.c`): `Model_ParseWavefrontObj` reads the vertices and faces of a Wavefront OBJ file, splitting faces with more than three corners into a fan of triangles. `Model_FitToUnitBox` then centres the mesh and scales it uniformly into `[-1, 1]^3`, so models in any unit can be fed to the same camera. It also works out one normal per vertex by adding up the normals of the faces meeting there: the file's own are ignored, since most OBJs have none. Those facet normals are deliberately left unnormalised before being added, so each face counts for as much surface as it actually has.

7. **Transformations** (`math/mat4.c`): `math/mat4.h` provides 4x4 matrices -- scale, translation, rotation about each axis, and a right-handed perspective projection -- composed with `Mat4_Multiply` and applied with `Mat4_TransformPoint`, which also does the perspective divide. `core/scene.c` chains them per node: each pose becomes one matrix, multiplied into its parent's and then into the camera's view-projection. Clip coordinates are mapped to pixels, and z becomes the depth the z-buffer sorts on.

   Two matrices travel down that tree rather than one, because **lighting** needs the model's
   place in the world on its own: `Scene_ShadeFor` takes a vertex normal into world space as a
   *direction* (no translation, or moving a model would relight it), and the brightness is an
   ambient floor plus Lambert's cosine law — how squarely the surface faces the light, which is
   the dot product of two unit vectors. Those brightnesses go to the rasteriser per corner and
   are interpolated across the face, which is Gouraud shading: a curved mesh shades smoothly
   instead of showing one flat tone per facet. Once the projection has been multiplied in, the
   world transform cannot be recovered, which is why it is carried separately.

8. **Window** (`platform/window.c`): the only code that talks to SDL3. `Show_Run` asks `Pipeline_RenderFrame` for a frame and hands the pixels to the sink; the window sink gives them to `Window_Present`, which copies them into an SDL texture shown in a resizable window, scaled with letterboxing so the image keeps its aspect ratio. `N` moves on to the next preset, `W` toggles wireframe, `C` turns the cover backdrop off and on, `Esc` quits.

9. **Audio in** (`platform/decoder.c`, or `platform/stream.c` when following mpd): ffmpeg decodes an mp3, m4a or wav into one float per sample, mixed to mono at 44.1 kHz, held in memory for the whole run. Following mpd takes the same samples from a named pipe instead, a few windows at a time as they are played, with no file and no track in memory. ffmpeg's types stop at the decoder; everything done with the samples afterwards is our own code.
`Decoder_LoadCover` pulls the track's cover art out of the same file — ffmpeg leaves it waiting
as an attached picture, so it needs no decode loop — and the conversion from its JPEG colour
(brightness plus two colour-difference channels, kept either at full resolution or at half in
each direction) into our packed RGB is ours as well, which is why no scaling library is linked.
A file with no cover is the ordinary case and not an error. `Decoder_DecodeCover` does the same
for a cover that arrived as loose bytes instead of a file, which is how mpd hands one over;
with no container to say what the bytes are, the JPEG marker and the PNG signature do, and
anything else is refused rather than guessed at. The decoder hands back plain pixels rather
than an image, because `platform/` must not depend on `draw/`.

10. **Playback and the cursor** (`platform/speaker.c`): SDL plays the track, topped up about a quarter second ahead each frame. What has been handed over minus what is still queued is the sample being heard right now, so analysis and sound stay in step without an audio thread.

11. **Listening** (`core/features.c`): every window of 1024 samples between the last frame and
the playback cursor is measured — not one per frame, which at 30 fps would step over a third of
the track and miss any kick that landed in the gap. Each window's ends are faded with a Hann
window and run through a radix-2 FFT; bin *k* covers *k × 44100 / 1024* Hz, so the magnitudes
are summed into bass (20-250 Hz), mid (250-4000) and treble (4000-16000) and squared into
energies.

What a band reports is **how loud it is against its own recent average**, not how much energy
it holds. Energy has no meaningful scale, so an absolute measure sits pinned near the top of
its range on a loud master and never moves; measured against its own history a band reads about
0.5 through steady music of any loudness, drops when it falls away and climbs towards 1 on a
hit. Milkdrop and projectM publish their bands the same way. A band carrying essentially
nothing is reported as silent rather than "normal for itself", which is what stops a pure bass
tone driving the treble.

A window whose bass energy stands 1.5× above the last second is a beat, and only the first such
window counts, so a loud passage fires once instead of every frame. Because one frame is far too
short to see, the beat also drives an envelope that starts at 1 and halves every 120 ms: `beat`
is for decisions taken once, `beatPulse` for anything that moves. Every decay here is a
half-life in seconds rather than a factor per call, so analysing more windows per second does
not quietly retune the whole visualizer.

12. **Reacting** (`core/scene.c`): the features go into `FrameParams`, and every node's binding table reads from it -- bass swells the mesh and pulls the camera back, the beat envelope lifts the mesh and widens the lens, the mids lean the whole scene, the treble turns the ring. With no track given, `Features_Idle` supplies a slow sine instead, so the app still animates.

13. **The Milkdrop pass** (`effects/`): before anything is drawn, the frame is built out of
the one before it. `feedback.c` works out, for each pixel, where it came from in the previous
frame — zoomed about the centre and turned a little — and samples that point bilinearly, then
dims it; bass widens the zoom, the mids turn it and a beat kicks both, so the trail breathes
with the music. `blur.c` softens the
result with two three-tap passes, which is what turns a stack of sharp copies into a glow. `palette.c` re-tints the whole frame, stepping to the next
tint on each beat. Then the scene is drawn on top, so fresh geometry stays sharp while the
trail it leaves is what warps and fades.

Last, and deliberately *outside* all of that, `sprite.c` lays the track's cover art over the
finished frame at a flat quarter weight, scaled to fill it, square on. This is Milkdrop's
custom sprite with its per-frame code removed: driven by the music it read as a separate object
tumbling in front of the scene, so nothing about it is driven at all. It goes in the pipeline's
**overlay** slot, which renders onto a copy that is never fed back — an effect inside the loop
is laid down again on its own warped output every frame, so a quarter-solid backdrop settles at
about four fifths and whites the picture out. The burn-out guard in `scenes/registry_test.c`
catches exactly that. The cover is not a preset knob: it belongs to the track, so every preset
wears it, and `C` turns it off.

14. **The frame budget** (`core/pipeline.c`): the warp and the blur both touch every pixel,
and measured at 1024x768 in the release build they cost 28 ms and 15 ms — far over the
33 ms a 30 fps frame allows, with the palette still to pay for. At 512x384 the same chain
costs about 13 ms (warp 7, blur 3.7, hue turn 2, and the turn is skipped outright in a frame
that asks for none), so that is the size the frame is rendered at, and SDL stretches it to a
window twice as wide. Reduced-resolution feedback buffers are what Milkdrop does too.
`make bench` re-measures the effects.

15. **The presets** (`scenes/`): with no `--model` given, the show picks one of eleven presets at
random and holds it sixteen seconds plus up to ten more, drawn per preset from the same seed,
then changes on the next beat — the random spread is most of why Milkdrop's shows never feel
scheduled. A big enough hit cuts to the next preset without waiting at all: the three bands
added together crossing a threshold changes it there and then, and that threshold then doubles
and eases back over twenty seconds, which is what stops a loud chorus changing the preset on
every frame of it. Three of the eleven wear the track's cover art. Each preset carries its own scene, camera and
`VisualKnobs`, which is what makes the effect chain's behaviour part of the preset instead
of a constant buried in the effects. `make test IMAGES=1` writes each preset's settled frame
to `build/images/preset-<name>.ppm`, so they can be looked at without running the app.

16. **The three ways in and out** (`app/`): the loop above is the same one in every mode.
Playing a track, the source tops up the speaker and reads the window under the playback
cursor; following mpd, it asks mpd where it is and reads the window under *that* cursor,
decoding whatever file mpd names; rendering, there is no clock at all — frame *n* is simply
at *n / 30* seconds, which is why a render never drops a frame and gives the same pictures
every time. The sink is either the window or an ffmpeg child process fed one PPM per frame,
the same PPM writer the draw tests dump images with. Playing and rendering end when the
music does; following keeps going, idling, because the player being paused is not a reason
to quit.


Still missing:

- **Near-plane clipping.** A triangle may now hang off any edge of the frame and be cut to it,
  but one with a corner *behind the camera* is still dropped whole rather than cut at the
  plane. The perspective divide has already turned such a corner into meaningless coordinates
  by the time the rasteriser sees it, so it is rejected earlier, on the `w` the projection
  reports. Cutting the triangle there instead is the upgrade.
- **A radial warp.** Milkdrop's `warp` ripples the feedback by distance from the centre. The
  sampler walks its source point by a constant per pixel, which is what makes it fast; a
  radial term would have to be computed per pixel, so it was left out rather than shipped as
  a knob that costs a third of the frame budget.
- Milkdrop's warp and composite **pixel shaders** have no equivalent here, which is the
  honest reason the presets answer to their categories rather than porting `.milk` files.

See [docs/project-plan.md](docs/project-plan.md) for the requirements these map to.

## References
- <https://en.wikipedia.org/wiki/MilkDrop>
- <https://www.geisswerks.com/milkdrop/>
