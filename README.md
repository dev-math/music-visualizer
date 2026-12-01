# music-visualizer

*[Leia em português](README.pt-BR.md)*

A Milkdrop-style real-time music visualizer in C17, written for a Computer Graphics
course (SIN5014). The course rule is the point of the project: **the rasterizer, the 3D
pipeline and the image effects are all written from scratch**. SDL3 only opens the window,
pushes the finished pixels to it and plays audio; ffmpeg only decodes and encodes. There is
no OpenGL, no engine and no image library.

![Four of the eleven scenes](docs/images/scene-presets.jpg)

*Four of the eleven scenes, as the program renders them: the faceted dome, the sheet of
standing waves, the waveform-and-spectrum ribbon, and a radial burst of the waveform —
each already carrying the feedback trail and hue drift of the effect chain.*

## Running it

```sh
visualizer [track.mp3]                  # play a track and watch it
visualizer --mpd                        # follow whatever mpd is playing
visualizer track.mp3 --render out.mp4   # write a video instead of a window
```

| Flag | What it does |
|---|---|
| *(positional)* | The track to play and measure. Without one the visuals still run, on a built-in idle pulse. |
| `--model file.obj` | Shows that mesh instead of cycling scenes. |
| `--seed N` | Fixes which scenes come up and in what order, so a run can be repeated exactly. |
| `--mpd` | Takes the music from [mpd](https://www.musicpd.org/) instead of playing it. `MPD_HOST` / `MPD_PORT` say where (default `127.0.0.1:6600`). |
| `--fifo PIPE` | The named pipe mpd's `fifo` output writes into. Only valid with `--mpd`; defaults to `$XDG_RUNTIME_DIR/mpd-fifo/mpd.fifo`. |
| `--render out.mp4` | Renders every frame to a video with the track's audio muxed in, as fast as the machine manages, with no window and no audio device. Needs a track. |

Four keys in the window: `N` next scene, `W` wireframe, `C` the album-cover backdrop off
and on, `Esc` quit. A `--render` opens no window, so it has none of them.

**Playing** and **rendering** end when the music ends. **Following** does not: mpd being
stopped, paused or unreachable falls back to the idle animation and the connection is
retried.

### Following mpd

Following reads mpd's socket four times a second for *what* is playing (and the bytes of
its cover art), and drains mpd's `fifo` output **every frame** for the sound itself. No
song file is ever opened, so a song change, a seek or a crossfade costs nothing — a pipe
has no cursor to keep in step with. Half a second of silence is taken as "nothing playing"
and falls back to idle.

mpd needs one extra output block in its own `mpd.conf` (mpd runs every output at once, so
this does not disturb playback). The format is pinned because raw samples carry no header:

```
audio_output {
    type "fifo"
    name "visualizer"
    path "/run/user/1000/mpd-fifo/mpd.fifo"
    format "44100:16:2"
}
```

From the dev container this also needs `--network=host` (mpd listens on loopback) and the
*directory* holding the fifo bind-mounted (a pipe is a file, and mounting the directory
survives mpd recreating the pipe). Neither belongs in this repo: put them in
`.devcontainer/local/extra.json` (gitignored, merged last) and run `make dev-rebuild`.

```json
{
  "runArgs": ["--network=host"],
  "mounts": [
    "source=${localEnv:XDG_RUNTIME_DIR}/mpd-fifo,target=/tmp/xdg/mpd-fifo,type=bind"
  ]
}
```

## Building

The host needs only podman and [mise](https://mise.jdx.dev); gcc, SDL3, ffmpeg and
clang-format live in the dev container, which mounts the host's Wayland and PulseAudio
sockets so windows and audio work.

```sh
mise install     # pinned host tools
make dev-up      # create or start the container
make dev-shell   # bash inside it
```

| Target | What it does |
|---|---|
| `make` | Debug build with ASan/UBSan → `build/debug/visualizer` |
| `make run` | Debug build and run (`MUSIC=track.m4a`, `MODEL=file.obj`) |
| `make run watch` | Rebuild and relaunch on `.c`/`.h` changes |
| `make test` | Build and run every `*_test.c` |
| `make test IMAGES=1` | Same, plus each test case and each scene's settled frame as `build/images/*.ppm` |
| `make bench` | The `*_benchmark_test.c` files at `-O2`, with timings per scenario |
| `make flamegraph` | uftrace + inferno → `build/flame/*.svg` |
| `make ci` | Format check + `-Werror` build + tests — the definition of done |
| `make release` | Optimized build → `build/release/visualizer` |
| `make image` | Distroless runtime image (run on the host) |
| `make dev-up` / `dev-shell` / `dev-down` / `dev-rebuild` | Container lifecycle (host) |

`git config core.hooksPath .githooks` once per clone makes every commit run `make ci` in a
clean container against the **staged** files.

## How it works

Sources live flat at the repo root, one folder per module, and the dependencies point one
way: `math/` → `draw/` → `core/` → `effects/` and `scenes/` → `app/` → `main.c`.
`platform/` is the only door to the outside, and `main.c` is the only file linked against
SDL — which is why every other module is also compiled into the test binaries with no SDL
at all.

### 1. Pixels, lines and triangles (`draw/`)

The framebuffer is a flat array of `width × height` 32-bit colours with a depth next to
every pixel. `Draw_Line` is Bresenham: integers only, one step at a time along the longer
axis. Filled triangles come two ways — by scanline, and through a bounding-box walk that
keeps the pixels whose barycentric coordinates are all positive and interpolates depth
*and* brightness from the three corners. Clamping that box to the frame is all the clipping
a bounding-box rasterizer needs, so a triangle may hang off any edge and only its visible
part is drawn.

![Wireframe against filled and shaded](docs/images/wireframe-vs-gouraud.jpg)

*The same OBJ mesh twice. Left: wireframe (`W`) — every triangle edge is a Bresenham line.
Right: the same triangles filled with the z-buffer on and shaded per vertex, so the surface
reads as curved rather than faceted.*

### 2. Depth

`Framebuffer_PutPixelDepth` writes a pixel only when it is nearer than what is already
there, so faces can be drawn in any order and the nearest one survives.

![Faces in file order against the z-buffer](docs/images/zbuffer-before-after.jpg)

*Left: triangles drawn in the order the OBJ file lists them, so the back of the teapot
paints over the front. Right: the same frame with the z-buffer on.*

### 3. Meshes and transforms (`mesh/`, `math/`)

`Model_ParseWavefrontObj` reads vertices and faces, fanning any face with more than three
corners into triangles, and `Model_FitToUnitBox` centres and scales the mesh into
`[-1, 1]³` so a model in any unit faces the same camera. One normal per vertex is summed
from the faces meeting there — the file's own are ignored, since most OBJs have none, and
the facet normals are left unnormalised so each face counts for as much surface as it
actually has.

`math/mat4.h` supplies scale, translation, rotation and a right-handed perspective, composed
with `Mat4_Multiply`. Two matrices travel down the scene tree rather than one, because
lighting needs the model's place in the world on its own: once the projection is multiplied
in, the world transform cannot be recovered. Brightness is an ambient floor plus Lambert's
cosine law, computed per vertex and interpolated across the face — Gouraud shading.

### 4. Listening (`core/features.c`)

ffmpeg decodes an mp3, m4a or wav to one float per sample, mono at 44.1 kHz. Every window
of 1024 samples between the last frame and the playback cursor is measured — not one per
frame, which at 30 fps would step over a third of the track and miss any kick that landed
in the gap. Each window is faded with a Hann window and run through a radix-2 FFT; the
magnitudes are summed into bass (20–250 Hz), mid (250–4000) and treble (4000–16000).

A band reports **how loud it is against its own recent average**, not how much energy it
holds: energy has no scale, so an absolute measure sits pinned near the top on a loud
master and never moves. Measured against its own history, a band reads about 0.5 through
steady music of any loudness and climbs towards 1 on a hit. A window whose bass energy
stands 1.5× above the last second is a beat, and only the first such window counts. Since
one frame is too short to see, the beat also drives an envelope that halves every 120 ms:
`beat` for decisions taken once, `beatPulse` for anything that moves.

![Waveform and spectrum](docs/images/waveform-and-spectrum.jpg)

*The `ribbon` scene drawing the analysis directly: the live line across the middle is the
window of samples, the strip below it is the FFT magnitudes bin by bin, and the colour
around both is the trail the effect chain leaves behind each frame.*

### 5. Scenes (`core/scene.c`, `scenes/`)

A scene is a **tree of nodes**, and it is data: the caller owns every node, normally as
static arrays, so `core/scene.c` allocates nothing and rendering never writes to a node. A
node carries a resting pose, optional content and children, and each node's transform is
multiplied into its parent's, so driving a parent moves everything beneath it. Four kinds
exist: `GROUP` (a transform only), `MODEL` (an OBJ mesh), `SURFACE` (a function of `u`, `v`
and the frame's parameters, evaluated over a grid and emitted as two triangles per cell,
with no mesh in between) and `WAVEFORM` (the sample window or the spectrum walked through
a function of the caller's choosing, drawn as a line strip or as dots).

Audio reaches the scene as **data, not code**. Each node holds a table of bindings
computing `value = offset + gain * source`:

```c
static const SceneBinding MESH_BINDINGS[] = {
    {SCENE_SOURCE_BASS,       SCENE_TARGET_SCALE_XYZ,  0.5f, 0.9f},
    {SCENE_SOURCE_BEAT_PULSE, SCENE_TARGET_POSITION_Y, 0.25f, 0.0f},
    {SCENE_SOURCE_SECONDS,    SCENE_TARGET_ROTATION_Y, 0.6f, 0.0f},
};
```

Sources are `SECONDS`, `BASS`, `MID`, `TREBLE`, `BEAT`, `BEAT_STRENGTH` and `BEAT_PULSE`;
targets are the scale, rotation and position axes. The camera is driven by the same kind of
table, with distance, tilt and field of view as targets. Retuning a look means editing a
table; a node that needs more can set an `Animate` callback, which runs after the bindings
and sees what they wrote.

A **scene preset** bundles the tree, the camera and the motion the effect chain should
apply — that last part matters, because a Milkdrop preset is as much about how the frame
moves as about what is drawn on it:

```c
typedef struct {
    float zoomRate;        // of the frame pushed outward per frame
    float spin;            // radians per frame about the pivot
    float pivotX, pivotY;  // 0 is the middle, -1 and 1 the edges
    float driftX, driftY;  // constant pan, in fractions of the frame
    float fade;            // brightness lost per frame
    int   blurPasses;      // 0 sharp, 1 soft, 2 softer
    float paletteDrift;    // hue turns per second between beats
    float audioGain;       // how hard the music modulates the motion
} VisualKnobs;
```

The names are Geiss's, but these are **amounts rather than absolutes**, so an all-zero
struct means "leave the frame alone" — Milkdrop's `zoom` is `1 + zoomRate` and its `decay`
is `1 - fade`. A C struct gets zero-initialised in a dozen places, and a zero meaning "zoom
to a point" would be a trap.

There are eleven, one per category of the projectM
[cream-of-the-crop](https://github.com/projectM-visualizer/presets-cream-of-the-crop)
collection, built with the technique in Geiss's
[preset authoring guide](https://www.geisswerks.com/milkdrop/milkdrop_preset_authoring.html).
**None is a port of a particular `.milk` file**: a Milkdrop preset is a parameter header
plus per-frame equations plus HLSL shaders, and this program has no equivalent for the
shaders. What carries over is the parameter header and the idea of each family.

| Scene | Category | What it is |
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

One is picked at random and held **16 seconds plus up to 10 more** (drawn per scene from
the same seed), after which the change waits for the next beat so it lands with the music —
the random spread is most of why Milkdrop's shows never feel scheduled. A loud enough hit
cuts early: the three bands added together crossing 2.2 out of a possible 3.0 changes the
scene there and then, and the threshold then doubles and eases back so a loud chorus gives
one change and not thirty.

### 6. The Milkdrop pass (`effects/`)

Before anything is drawn, the frame is built out of the one before it, by a chain of three
plugins run in order over the previous frame:

- **`feedback.c`** works out, for each pixel, where it came from in the previous frame —
  zoomed about the centre and turned a little — samples that point bilinearly and dims it.
  Bass widens the zoom, the mids turn it and a beat kicks both.
- **`blur.c`** softens the result with two three-tap passes, which is what turns a stack of
  sharp copies into a glow.
- **`palette.c`** turns the whole frame's hue, steadily at the scene's drift and with a jump
  on each beat.

Then the scene is drawn on top, so fresh geometry stays sharp while the trail it leaves is
what warps and fades.

![Feedback, zoom, blur and decay](docs/images/feedback-warp-blur.jpg)

*What the chain adds. Left: a waveform scene with the full chain — each frame is the
previous one zoomed, turned, blurred and dimmed, so the line leaves a breathing trail.
Right: a tunnel scene, where one small ring plus a steady zoom is the whole depth effect.*

Effects are plugins: the core owns a four-function descriptor (`name`, `Create`, `Render`,
`Destroy`), `PluginChain` holds one state per plugin and runs them in order, and
`effects/registry.c` is the only file that names the concrete effects. A plugin is told
only its `FrameContext` — the frame's parameters plus the previous framebuffer — which is
why an effect can be tested by handing it two framebuffers and a struct. Registration is
static: one array, no `dlopen`.

### 7. The album cover

The track's cover art is drawn by `sprite.c` at a flat quarter weight, scaled to fill the
frame, and it sits in the pipeline's **overlay** slot — run after the scene, onto a copy
that is never fed back. The distinction is the whole design: anything inside the chain is
laid down again on its own warped output every frame, so a quarter-solid backdrop settles
at about four fifths and whites the picture out. The burn-out guard in
`scenes/registry_test.c` catches exactly that. The cover is not a scene knob — it belongs
to the track, so every scene wears it, and `C` turns it off.

![The cover as a backdrop](docs/images/cover-backdrop.jpg)

*The same frame without the cover and with it. The cover fills the frame behind the scene
at a quarter weight, which is also why it has a key of its own.*

The cover also gives the frame its *colours*. `Image_Palette` counts the cover's pixels in
groups of the top three bits of each channel — 512 groups, coarse enough that one sky
counts as one colour — and takes the four fullest as their own averages. That palette is
taken once per track, and `palette.c` then pulls each pixel a tenth of the way per frame
towards whichever entry is closest to it **in brightness, at the pixel's own brightness**:
a pixel changes colour without gaining light. That last part is what makes it safe inside
the feedback loop, where blending straight towards the entry instead let an all-white cover
walk a scene to white. Since the answer depends on nothing but a pixel's brightness, all
256 are worked out once a frame and the pass is a lookup.

### 8. The frame budget

The warp and the blur both touch every pixel. Measured at 1024×768 in the release build
they cost 28 ms and 15 ms — far over the 33 ms a 30 fps frame allows. At **512×384** the
whole chain costs about 13 ms (warp 7, blur 3.7, hue turn 2, plus about 2 ms for the cover
tint, each skipped outright when a frame asks for none), so that is the size the frame is
rendered at and SDL stretches it to a window twice as wide. Reduced-resolution feedback
buffers are what Milkdrop does too. `make bench` re-measures this.

### 9. One loop, three ways in and out (`app/`)

There is one frame loop, in `show.c`. What differs between the modes is only where a
frame's time and audio come from (`FrameSource`) and where the finished frame goes
(`FrameSink`) — two structs of function pointers plus an opaque state, which is also what
lets the loop be tested against fakes.

| Mode | Source | Sink |
|---|---|---|
| Playing | Tops up the speaker, reads the window under the playback cursor | The SDL window |
| Following | Asks mpd where it is, drains the fifo | The SDL window |
| Rendering | No clock at all: frame *n* is at *n / 30* seconds | An ffmpeg child fed one PPM per frame |

Running out of music ends the show and is *not* a failure; a sink that breaks — a dead pipe
— is. Because a render has no clock, it never drops a frame and gives the same pictures
every time.

## Known gaps

- **Near-plane clipping.** A triangle may hang off any edge of the frame and be cut to it,
  but one with a corner *behind the camera* is dropped whole rather than cut at the plane.
- **A radial warp.** Milkdrop's `warp` ripples the feedback by distance from the centre.
  The sampler walks its source point by a constant per pixel, which is what makes it fast;
  a radial term would cost a third of the frame budget.
- Milkdrop's warp and composite **pixel shaders** have no equivalent here, which is the
  honest reason the scenes answer to their categories rather than porting `.milk` files.

See [docs/project-plan.md](docs/project-plan.md) for the requirements these map to.

## References

- <https://en.wikipedia.org/wiki/MilkDrop>
- <https://www.geisswerks.com/milkdrop/>
