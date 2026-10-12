#!/usr/bin/env bash
# Copies a binary plus the shared libraries ldd resolves for it into a root
# filesystem that the distroless runtime stage copies wholesale.
#
#   scripts/collect-runtime.sh build/release/visualizer /tmp/rootfs
#
# ldd does not see libraries loaded with dlopen (SDL3's Wayland/audio
# backends); those must be added explicitly once the window exists.
set -euo pipefail

if [[ $# -ne 2 ]]; then
    echo "usage: $0 <binary> <rootfs-dir>; got $# argument(s): $*" >&2
    exit 2
fi
binary=$1
rootfs=$2

install -D -m 0755 "$binary" "$rootfs/usr/local/bin/$(basename "$binary")"

ldd "$binary" | awk '$2 == "=>" && $3 ~ /^\// { print $3 } $1 ~ /^\// { print $1 }' |
    while read -r lib; do
        cp --parents --dereference "$lib" "$rootfs"
    done
