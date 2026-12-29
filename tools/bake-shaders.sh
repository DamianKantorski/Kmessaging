#!/usr/bin/env bash
# shaders/*.frag -> *.frag.qsb, what the app has in it: for OpenGL (Linux),
# Direct3D (Windows) and Vulkan. Kept in the repository, so that a build needs
# no Qt Shader Tools. In the format of Qt 6.4: an older Qt than the one here
# (Ubuntu's) must read it.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../shaders"
qsb="$(command -v qsb || echo /usr/lib/qt6/bin/qsb)"
for f in *.frag; do
    "$qsb" --qt6 --qsbversion 64 -o "$f.qsb" "$f"
    echo "$f.qsb"
done
