#!/usr/bin/env bash
# Build MovieArchive.nro with the official devkitPro Switch image.
# The devkitPro package server is blocked on this network, so the container is used.
# The UI and the player use borealis's deko3d backend (see PLAN.md, 6c).
set -euo pipefail
IMG=docker.io/devkitpro/devkita64:latest
cd "$(dirname "$0")"

podman run --rm --userns=keep-id -v "$PWD:/work" -w /work "$IMG" bash -lc '
    # main.cpp prints the build time in the log at start; rebuild it every time
    # so that stamp always names this build.
    touch src/main.cpp
    cmake -B build_switch -DPLATFORM_SWITCH=ON -DUSE_DEKO3D=ON -DCMAKE_BUILD_TYPE=Release
    make -C build_switch MovieArchive.nro -j"$(nproc)"
'

ls -lh build_switch/MovieArchive.nro
