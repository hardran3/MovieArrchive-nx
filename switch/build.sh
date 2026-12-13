#!/usr/bin/env bash
# Build MovieArchive.nro with the official devkitPro Switch image.
# The devkitPro package server is blocked on this network, so the container is used.
# The UI and the player use borealis's deko3d backend (see PLAN.md, section 10).
set -euo pipefail
IMG=docker.io/devkitpro/devkita64:latest
cd "$(dirname "$0")"

# The libraries under library/ are clones and are not in this repository, so a
# patch to one of them lives in patches/ and the build applies it. When the
# marker line is already in the file, the patch is in and nothing happens.
apply_patch()
{
    local dir="$1"     # the clone the patch is written against
    local patch="$2"
    local file="$3"    # the one file the patch changes
    local marker="$4"  # a line that only the patched file has

    if [ ! -f "$file" ]; then
        echo "build.sh: $file is missing, cannot patch it"
        return 1
    fi
    if grep -qF "$marker" "$file"; then
        return 0
    fi

    echo "build.sh: applying $(basename "$patch")"
    patch -p1 --batch -d "$dir" < "$patch"
}

apply_patch library/borealis patches/borealis-recycler-row-scroll.patch \
    library/borealis/library/lib/views/recycler.cpp \
    'if (targetIndex >= 0 && targetIndex < static_cast<long>(this->cacheIndexPathData.size()))'

apply_patch library/borealis patches/borealis-scrolling-frame-focus-row.patch \
    library/borealis/library/lib/views/scrolling_frame.cpp \
    '    View* row = getDefaultFocus();'

podman run --rm --userns=keep-id -v "$PWD:/work" -w /work "$IMG" bash -lc '
    # main.cpp prints the build time in the log at start, and core/build_info.cpp
    # holds the stamp the Settings screen shows. Rebuild both every time: an object
    # kept from an older build leaves an old date on the card.
    touch src/main.cpp src/core/build_info.cpp
    cmake -B build_switch -DPLATFORM_SWITCH=ON -DUSE_DEKO3D=ON -DCMAKE_BUILD_TYPE=Release
    make -C build_switch MovieArchive.nro -j"$(nproc)"
'

ls -lh build_switch/MovieArchive.nro
