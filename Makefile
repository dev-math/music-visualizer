CC := cc
WARN_FLAGS := -std=c17 -Wall -Wextra -Wpedantic
DEBUG_FLAGS := -O0 -g -fno-omit-frame-pointer -fsanitize=address,undefined
RELEASE_FLAGS := -O2 -DNDEBUG

# Recursive (=) so pkg-config only runs for targets that compile.
SDL_CFLAGS = $(shell pkg-config --cflags sdl3)
SDL_LIBS = $(shell pkg-config --libs sdl3)

# Sources live at the repo root. Unit tests sit next to the code (*_test.c);
# tests/ holds higher-level tests. Both are kept out of the app build.
APP_SRC := $(filter-out %_test.c,$(wildcard *.c))
APP_HDR := $(wildcard *.h)
LIB_SRC := $(filter-out main.c,$(APP_SRC))
TEST_SRC := $(wildcard *_test.c tests/*_test.c)
FORMAT_SRC := $(wildcard *.[ch] tests/*.[ch])

DEBUG_BIN := build/debug/visualizer
RELEASE_BIN := build/release/visualizer
TEST_BINS := $(TEST_SRC:%.c=build/%)
BENCH_BINS := $(patsubst %.c,build/bench/%,$(wildcard *_benchmark_test.c))

IMAGE_NAME := cg-visualizer

# Tools come from mise.toml; `mise exec` works without shell activation.
DEVCONTAINER := mise exec -- devcontainer
JQ := mise exec -- jq
# Naming the tool makes mise install it if missing, so a mise.toml bump
# applies in a running container without recreating it.
WATCHEXEC := mise exec watchexec -- watchexec
# Personal additions (mounts, env, lifecycle commands) merged into the
# project config; lives outside the repo and is optional.
DEVCONTAINER_PERSONAL ?= $(HOME)/.config/devcontainer/personal.json
DEVCONTAINER_LOCAL := .devcontainer/local/devcontainer.json
DEVCONTAINER_ARGS = --workspace-folder . --override-config $(DEVCONTAINER_LOCAL) --docker-path podman

.PHONY: all run watch test bench ci release image clean format format-check sdl3-check \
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
	./$(DEBUG_BIN)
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

sdl3-check:
	@pkg-config --exists sdl3 || { echo "error: pkg-config cannot find sdl3 (expected libsdl3-dev; build inside the dev container)" >&2; exit 1; }

$(DEBUG_BIN): $(APP_SRC) $(APP_HDR) | sdl3-check format
	@mkdir -p $(@D)
	$(CC) $(WARN_FLAGS) $(EXTRA_CFLAGS) $(DEBUG_FLAGS) $(SDL_CFLAGS) -o $@ $(APP_SRC) $(SDL_LIBS) -lm

$(RELEASE_BIN): $(APP_SRC) $(APP_HDR) | sdl3-check
	@mkdir -p $(@D)
	$(CC) $(WARN_FLAGS) $(EXTRA_CFLAGS) $(RELEASE_FLAGS) $(SDL_CFLAGS) -o $@ $(APP_SRC) $(SDL_LIBS) -lm

# Tests link the non-main sources without SDL, so they run headless.
# _POSIX_C_SOURCE exposes fork/waitpid under -std=c17 for CHECK_ABORTS.
build/%_test: %_test.c tests/check.h $(LIB_SRC) $(APP_HDR) | format
	@mkdir -p $(@D)
	$(CC) $(WARN_FLAGS) $(EXTRA_CFLAGS) $(DEBUG_FLAGS) -D_POSIX_C_SOURCE=200809L -I. -o $@ $< $(LIB_SRC) -lm

build/bench/%_test: %_test.c tests/check.h $(LIB_SRC) $(APP_HDR) | format
	@mkdir -p $(@D)
	$(CC) $(WARN_FLAGS) $(EXTRA_CFLAGS) $(RELEASE_FLAGS) -D_POSIX_C_SOURCE=200809L -I. -o $@ $< $(LIB_SRC) -lm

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

# Regenerated on every use so edits to (or removal of) the personal file apply.
# Passed as --override-config: the CLI requires the name devcontainer.json and
# keeps resolving relative paths (../Containerfile) from .devcontainer/.
$(DEVCONTAINER_LOCAL): FORCE
	@mkdir -p $(@D)
	@if [ -f "$(DEVCONTAINER_PERSONAL)" ]; then \
		$(JQ) --slurpfile personal "$(DEVCONTAINER_PERSONAL)" \
			-f scripts/merge-devcontainer.jq .devcontainer/devcontainer.json > $@.tmp \
		&& mv $@.tmp $@; \
	else \
		echo "note: no personal devcontainer config at $(DEVCONTAINER_PERSONAL); using project config only" >&2; \
		cp .devcontainer/devcontainer.json $@; \
	fi

FORCE:
