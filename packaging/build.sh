#!/bin/sh
# Builds and tests the pacman packages in clean containers: `packaging/build.sh [x86_64] [aarch64]`, this machine's
# own by default. The other one is emulated, and takes some minutes. Needs podman and git. They end up in packaging/out/.
set -eu
cd "$(dirname "$0")"
version=$(sed -n 's/^ *version: "\(.*\)"/\1/p' ../package.blood)
grep -qx "pkgver=$version" PKGBUILD || { echo "package.blood says $version: write it in PKGBUILD too" >&2; exit 1; }
grep -q "/v$version/vivarium-$version-" ../README.md || { echo "package.blood says $version: write it in README.md too" >&2; exit 1; }
[ $# -gt 0 ] || set -- "$(uname -m | sed s/arm64/aarch64/)"

mkdir -p out
# What git follows, as it is now, committed or not.
git status > /dev/null        # or a file saved again without a change makes the next line fail, in silence
now=$(git stash create)
(cd .. && git archive --prefix="vivarium-$version/" -o "packaging/vivarium-$version.tar.gz" "${now:-HEAD}")
for arch; do
  case $arch in
    x86_64)  platform=linux/amd64 base=sha256:2c7d68503aa1bc6752ffe1a4b6eaa50ff42cabb4e9f18062305785a257a80761 ;;
    aarch64) platform=linux/arm64 base=sha256:8246a8f98193273eef5768debff9fd9e267b1d9f1ea4e90b0f797999f7e4f471 ;;
    *) echo "no package for $arch" >&2; exit 1 ;;
  esac
  podman build --platform "$platform" --build-arg "BASE=ghcr.io/omacom/omarchy-pkg-builder@$base" -t "vivarium-build:$arch" - < Containerfile
  podman run --rm --platform "$platform" --userns=keep-id:uid=1000,gid=1000 -v "$PWD:/packaging" -w /packaging \
    -e BUILDDIR=/tmp -e SRCDEST=/packaging/out -e PKGDEST=/packaging/out \
    -e PACKAGER='Jumacbook <33217498+Jumacbook@users.noreply.github.com>' "vivarium-build:$arch" makepkg --force
done
