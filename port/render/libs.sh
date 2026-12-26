#!/usr/bin/env bash
# Usage: port/render/libs.sh. Unpacks Debian's 32-bit software OpenGL into build-host/mesa-gl, for the
# reference pictures of port/render/shot.sh. Installs nothing. Needs Debian's apt. The software Vulkan
# is the Driver 2 port's (deps/lavapipe, its port/render/lavapipe.sh).
set -e
D="$(cd "$(dirname "$0")/../.." && pwd)/build-host/mesa-gl"
mkdir -p "$D/state/lists/partial" "$D/cache/archives/partial" "$D/root"; : >"$D/status"
A="-o Dir::State=$D/state -o Dir::State::status=$D/status -o Dir::Cache=$D/cache -o APT::Architecture=i386 -o APT::Architectures=i386 -o Debug::NoLocking=1 -o APT::Sandbox::User= -o APT::Install-Recommends=0"
apt-get $A update
apt-get $A -y --download-only install libegl1 libegl-mesa0 libgl1 libgl1-mesa-dri libgles2
for f in "$D"/cache/archives/*.deb; do dpkg-deb -x "$f" "$D/root"; done
du -sh "$D/root"
