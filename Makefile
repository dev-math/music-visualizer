CC := cc
WARN_FLAGS := -std=c17 -Wall -Wextra -Wpedantic
DEBUG_FLAGS := -O0 -g -fno-omit-frame-pointer -fsanitize=address,undefined
RELEASE_FLAGS := -O2 -DNDEBUG

# Recursive (=) so pkg-config only runs for targets that compile.
SDL_CFLAGS = $(shell pkg-config --cflags sdl3)
SDL_LIBS = $(shell pkg-config --libs sdl3)
# ffmpeg decodes mp3/m4a into samples; the analysis and everything visual is
# ours. Test binaries link it too, because the decoder is part of LIB_SRC.
AUDIO_PKGS := libavformat libavcodec libavutil libswresample
AUDIO_CFLAGS = $(shell pkg-config --cflags $(AUDIO_PKGS))
AUDIO_LIBS = $(shell pkg-config --libs $(AUDIO_PKGS))

# One folder per module (math, platform, draw, mesh, core, effects, app),
# main.c at the root as the wiring. Unit tests sit next to the code they cover
# (*_test.c); tests/ holds the harness and higher-level tests. SDL_SRC and the
# entry point stay out of LIB_SRC, so every other module also links into the
# test binaries, which build without SDL and run headless. That is a link-time
# rule, not a header one: a file that only calls Window_* or Speaker_* has to
# stay out of LIB_SRC too, or the test binaries fail to link.
SDL_SRC := platform/window.c platform/speaker.c
MAIN_SRC := main.c
ALL_SRC := $(wildcard *.c */*.c)
LIB_SRC := $(filter-out $(SDL_SRC) $(MAIN_SRC) %_test.c,$(ALL_SRC))
APP_SRC := $(LIB_SRC) $(SDL_SRC) $(MAIN_SRC)
APP_HDR := $(wildcard *.h */*.h)
TEST_SRC := $(wildcard */*_test.c)
FORMAT_SRC := $(wildcard *.[ch] */*.[ch])

DEBUG_BIN := build/debug/visualizer
RELEASE_BIN := build/release/visualizer
TEST_BINS := $(TEST_SRC:%.c=build/%)
BENCH_BINS := $(patsubst %.c,build/bench/%,$(wildcard */*_benchmark_test.c))

IMAGE_NAME := cg-visualizer

# What `make run` opens; override with `make run MODEL=path/to.obj` and
# `MUSIC=path/to/track.m4a`. Without MUSIC the scene animates on its own.
#
# MODEL is deliberately EMPTY. `--model` replaces the whole preset table with
# the one mesh preset (main.c's choose_presets), and a table of one never
# changes -- so defaulting it here pinned `make run` to a single static object
# and quietly switched off the preset rotation that is the point of the
# program. Ask for a mesh when you want to look at a mesh.
MODEL ?=
MUSIC ?=
MODEL_FLAG = $(if $(MODEL),--model $(MODEL))

# Tools come from mise.toml; `mise exec` works without shell activation.
DEVCONTAINER := mise exec -- devcontainer
JQ := mise exec -- jq
# Naming the tool makes mise install it if missing, so a mise.toml bump
# applies in a running container without recreating it.
WATCHEXEC := mise exec watchexec -- watchexec
INFERNO := mise exec cargo:inferno -- inferno-flamegraph
# Personal additions (mounts, env, lifecycle commands) merged into the
# project config; lives outside the repo and is optional.
DEVCONTAINER_PERSONAL ?= $(HOME)/.config/devcontainer/personal.json
# The same, for this checkout only: additions that belong to this project on
# this machine rather than to you everywhere, such as joining the network mpd
# listens on. Gitignored with the rest of .devcontainer/local/, and merged
# last, so it wins over the personal file where they disagree.
DEVCONTAINER_EXTRA ?= .devcontainer/local/extra.json
DEVCONTAINER_LOCAL := .devcontainer/local/devcontainer.json
DEVCONTAINER_ARGS = --workspace-folder . --override-config $(DEVCONTAINER_LOCAL) --docker-path podman

.PHONY: all run watch test bench flamegraph ci release image clean format format-check deps-check \
	dev-up dev-shell dev-rebuild dev-down FORCE

all: $(DEBUG_BIN)

# `make run watch` rebuilds and relaunches on .c/.h changes (watchexec skips
# gitignored paths such as build/). No dependency on the binary here so a
# failed build keeps watching instead of exiting; the nested make only sees
# the `run` goal, so it builds and launches once.
ifneq ($(filter watch,$(MAKECMDGOALS)),)
run:
	$(WATCHEXEC) --restart --exts c,h -- $(MAKE) run
else
run: $(DEBUG_BIN)
	./$(DEBUG_BIN) $(MUSIC) $(MODEL_FLAG)
endif

watch:
ifeq ($(filter run,$(MAKECMDGOALS)),)
	$(error watch only modifies run; use 'make run watch')
else
	@:
endif

release: $(RELEASE_BIN)

# Runs every binary even after a failure, then names the ones that failed.
# `make test IMAGES=1` also lets tests write debug images (PPM) to IMAGES_DIR.
IMAGES_DIR := build/images

test: $(TEST_BINS)
	@$(if $(IMAGES),rm -rf $(IMAGES_DIR) && mkdir -p $(IMAGES_DIR);) \
	failed=""; \
	for t in $(TEST_BINS); do \
		echo; echo "##### $$t"; \
		$(if $(IMAGES),CHECK_IMAGES_DIR=$(IMAGES_DIR)) ./$$t || failed="$$failed $$t"; \
	done; \
	echo; \
	$(if $(IMAGES),echo "images: $(IMAGES_DIR)";) \
	if [ -n "$$failed" ]; then echo "FAILED:$$failed"; exit 1; fi; \
	echo "ALL TEST BINARIES PASSED"

# Benchmarks are also *_test.c, so `make test` smoke-runs them (-O0 + ASan,
# timings meaningless). `make bench` builds them like the release (-O2, NDEBUG)
# and draws BENCH_PIXELS pixels per scenario.
BENCH_PIXELS ?= 10000000

bench: $(BENCH_BINS)
	@for b in $(BENCH_BINS); do echo "##### $$b"; ./$$b $(BENCH_PIXELS) || exit 1; done

# `make flamegraph` records the benchmarks with uftrace (built with -pg, so
# every call of our functions is traced) and renders build/flame/<name>.svg
# with inferno; open it in a browser (click to zoom, ctrl+f to search). Tracing
# costs much more per call than tiny functions like put_pixel take, so their
# share is inflated: use it to see where calls go, and make bench for timing.
FLAME_PIXELS ?= 20000
FLAME_SVGS := $(BENCH_BINS:build/bench/%=build/flame/%.svg)

flamegraph: $(FLAME_SVGS)
	@printf 'flame graph: %s\n' $(FLAME_SVGS)

ci: format-check
	$(MAKE) EXTRA_CFLAGS=-Werror all test

image:
	podman build --target runtime -t $(IMAGE_NAME) .

clean:
	rm -rf build

# Debug and test builds format first (order-only, so it runs before compiling
# without forcing rebuilds); ci only checks, so unformatted commits still fail.
format:
	clang-format -i $(FORMAT_SRC)

format-check:
	clang-format --dry-run -Werror $(FORMAT_SRC)

# Names the missing library instead of letting the compiler fail on a header.
deps-check:
	@for pkg in sdl3 $(AUDIO_PKGS); do \
		pkg-config --exists $$pkg || { echo "error: pkg-config cannot find $$pkg (build inside the dev container; after a Containerfile change run make dev-rebuild)" >&2; exit 1; }; \
	done

$(DEBUG_BIN): $(APP_SRC) $(APP_HDR) | deps-check format
	@mkdir -p $(@D)
	$(CC) $(WARN_FLAGS) $(EXTRA_CFLAGS) $(DEBUG_FLAGS) -I. $(SDL_CFLAGS) $(AUDIO_CFLAGS) -o $@ $(APP_SRC) $(SDL_LIBS) $(AUDIO_LIBS) -lm

$(RELEASE_BIN): $(APP_SRC) $(APP_HDR) | deps-check
	@mkdir -p $(@D)
	$(CC) $(WARN_FLAGS) $(EXTRA_CFLAGS) $(RELEASE_FLAGS) -I. $(SDL_CFLAGS) $(AUDIO_CFLAGS) -o $@ $(APP_SRC) $(SDL_LIBS) $(AUDIO_LIBS) -lm

# Tests link the non-main sources without SDL, so they run headless.
# _POSIX_C_SOURCE exposes fork/waitpid under -std=c17 for CHECK_ABORTS.
build/%_test: %_test.c tests/check.h $(LIB_SRC) $(APP_HDR) | format
	@mkdir -p $(@D)
	$(CC) $(WARN_FLAGS) $(EXTRA_CFLAGS) $(DEBUG_FLAGS) -D_POSIX_C_SOURCE=200809L -I. $(AUDIO_CFLAGS) -o $@ $< $(LIB_SRC) $(AUDIO_LIBS) -lm

# The smoke test runs the app binary itself, so it has to be built first.
build/tests/app_smoke_test: $(DEBUG_BIN)

build/bench/%_test: %_test.c tests/check.h $(LIB_SRC) $(APP_HDR) | format
	@mkdir -p $(@D)
	$(CC) $(WARN_FLAGS) $(EXTRA_CFLAGS) $(RELEASE_FLAGS) -D_POSIX_C_SOURCE=200809L -I. $(AUDIO_CFLAGS) -o $@ $< $(LIB_SRC) $(AUDIO_LIBS) -lm

build/flame/%_test: %_test.c tests/check.h $(LIB_SRC) $(APP_HDR) | format
	@mkdir -p $(@D)
	$(CC) $(WARN_FLAGS) $(EXTRA_CFLAGS) $(RELEASE_FLAGS) -pg -fno-omit-frame-pointer -fno-inline-functions-called-once -g -D_POSIX_C_SOURCE=200809L -I. $(AUDIO_CFLAGS) -o $@ $< $(LIB_SRC) $(AUDIO_LIBS) -lm

# Re-recorded on every run (FORCE), so FLAME_PIXELS changes take effect.
# PRECIOUS keeps make from deleting the -pg binary as an intermediate file.
.PRECIOUS: build/flame/%_test
build/flame/%.svg: build/flame/% FORCE
	@command -v uftrace >/dev/null || { echo "error: uftrace not found (rebuild the dev container: make dev-rebuild)" >&2; exit 1; }
	rm -rf $<.uftrace
	uftrace record --data $<.uftrace $< $(FLAME_PIXELS)
	uftrace dump --data $<.uftrace --flame-graph > $<.folded
	$(INFERNO) --title "$* ($(FLAME_PIXELS) pixels per scenario)" $<.folded > $@

dev-up: $(DEVCONTAINER_LOCAL)
	$(DEVCONTAINER) up $(DEVCONTAINER_ARGS)

dev-rebuild: $(DEVCONTAINER_LOCAL)
	$(DEVCONTAINER) up $(DEVCONTAINER_ARGS) --remove-existing-container

dev-shell: $(DEVCONTAINER_LOCAL)
	$(DEVCONTAINER) exec $(DEVCONTAINER_ARGS) bash

# Stop, not remove: recreating rebuilds the feature layer and re-maps the
# image for keep-id (~3 min); restarting a stopped container takes seconds.
# Use dev-rebuild after changing devcontainer.json, personal.json or the image.
dev-down:
	@ids=$$(podman ps -q --filter "label=devcontainer.local_folder=$(CURDIR)"); \
	if [ -n "$$ids" ]; then podman stop $$ids; fi

# Regenerated on every use so edits to (or removal of) either overlay apply.
# Passed as --override-config: the CLI requires the name devcontainer.json and
# keeps resolving relative paths (../Containerfile) from .devcontainer/.
# An overlay that is not there becomes /dev/null, which jq slurps as nothing
# and the merge leaves the config alone -- so both are genuinely optional.
$(DEVCONTAINER_LOCAL): FORCE
	@mkdir -p $(@D)
	@personal="$(DEVCONTAINER_PERSONAL)"; \
	if [ ! -f "$$personal" ]; then \
		echo "note: no personal devcontainer config at $$personal; using project config only" >&2; \
		personal=/dev/null; \
	fi; \
	extra="$(DEVCONTAINER_EXTRA)"; \
	[ -f "$$extra" ] || extra=/dev/null; \
	$(JQ) --slurpfile personal "$$personal" --slurpfile extra "$$extra" \
		-f scripts/merge-devcontainer.jq .devcontainer/devcontainer.json > $@.tmp \
	&& mv $@.tmp $@

FORCE:
