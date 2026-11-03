# <name>

This is a music visualization tool, inspired by Milkdrop.
Made for a grade project at my bachelor class about Computer Graphics

<!-- Screenshots -->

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
| `make run` | Debug build and run |
| `make run watch` | Rebuild and relaunch on `.c`/`.h` changes |
| `make test` | Build and run every `*_test.c` (unit tests next to the code at the repo root, higher-level tests in `tests/`) |
| `make test IMAGES=1` | Same, and the draw tests also write each case as a scaled-up image to `build/images/*.ppm` (failing cases prefixed `FAIL-`) |
| `make bench` | Build the `*_benchmark_test.c` files like the release (`-O2`, no asserts or sanitizers) and print timings per scenario (`BENCH_PIXELS=` sets the work per scenario, default 10M pixels) |
| `make flamegraph` | Record the benchmarks with uftrace and render `build/flame/*.svg` flame graphs with inferno (open in a browser; tracing inflates tiny functions, so use `make bench` for timings) |
| `make format` | Apply clang-format (also runs automatically before `make`, `make run` and `make test`) |
| `make ci` | Format check + `-Werror` build + tests (what the pre-commit hook runs) |
| `make release` | Optimized build → `build/release/visualizer` |
| `make image` | Distroless runtime image `cg-visualizer` (run on the host) |
| `make clean` | Remove `build/` |

Pre-commit CI, activated once per clone with `git config core.hooksPath .githooks`: every commit runs `make ci` in a clean container against the **staged** files, and a failure blocks the commit.

## How does it work?

The visualizer draws every frame itself, pixel by pixel, without OpenGL.

1. **Framebuffer**: represent our canvas, the image being drawn, a flat array of `width × height` 32-bit colors in row-major order. Drawing code writes pixels into it with `Framebuffer_PutPixel`.
The canvas representation start at (0,0) at goes to top-left to bottom-right (x,y).

2. **PPM output**: saves a framebuffer as a `.ppm` image file, to inspect a frame without a window.

3. **Line drawing**: `Draw_Line` draws a straight line between two pixels with Bresenham's algorithm, stepping one pixel at a time along the longer axis using only integers. `Draw_TrianglePerimeter` outlines a triangle with three of them.

4. **Triangle filling**: `Draw_FilledTriangle` fills a triangle by scanlines. `Draw_FilledTriangleDepth` fills it with the z-buffer on: it walks the triangle's bounding box, keeps the pixels whose barycentric coordinates are all positive, and interpolates each pixel's depth from the three corners.

5. **Z-buffer**: the framebuffer stores a depth next to every pixel. `Framebuffer_PutPixelDepth` writes a pixel only when it is nearer than whatever is already there, so faces can be drawn in any order and the nearest one survives. `Framebuffer_Clear` resets colours and depths once per frame.

6. **Meshes**: `Model_ParseWavefrontObj` reads the vertices and faces of a Wavefront OBJ file, splitting faces with more than three corners into a fan of triangles. `Model_FitToUnitBox` then centres the mesh and scales it uniformly into `[-1, 1]^3`, so models in any unit can be fed to the same camera.

7. **Transformations**: `transform.h` provides 4x4 matrices -- scale, translation, rotation about each axis, and a right-handed perspective projection -- composed with `Mat4_Multiply` and applied with `Mat4_TransformPoint`, which also does the perspective divide. `main.c` chains them into one model-to-clip matrix per frame: the mesh is scaled, spun about y, tilted, pushed away from the camera and projected. Clip coordinates are mapped to pixels, and z becomes the depth the z-buffer sorts on.

8. **Window**: `main.c` is the only code that talks to SDL3. Every frame it clears the framebuffer, draws the model and copies the result into an SDL texture, shown in a resizable window, scaled with letterboxing so the image keeps its aspect ratio. `W` toggles wireframe, `Esc` quits.

Triangles that fall outside the viewport are skipped: the rasteriser requires on-screen corners and there is no clipping stage yet.

Planned next: audio analysis (FFT) driving the scene, and Milkdrop-style feedback effects (see [docs/project-plan.md](docs/project-plan.md)).

## References
- <https://en.wikipedia.org/wiki/MilkDrop>
- <https://www.geisswerks.com/milkdrop/>
