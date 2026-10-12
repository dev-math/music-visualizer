#!/usr/bin/env bash
# Runs `make ci` in the dev container against the *staged* tree, so the
# pre-commit result reflects exactly what is being committed.
set -euo pipefail

repo_root=$(git rev-parse --show-toplevel)
staged_tree=$(mktemp -d)
trap 'rm -rf "$staged_tree"' EXIT

git -C "$repo_root" checkout-index --all --prefix="$staged_tree/"

podman build --quiet --target dev -t cg-dev "$repo_root" >/dev/null
podman run --rm --userns=keep-id \
    -v "$staged_tree":/work:Z -w /work \
    cg-dev make ci
