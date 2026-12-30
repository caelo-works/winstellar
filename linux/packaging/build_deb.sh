#!/bin/bash
# Build the .deb for the distribution this runs on, from the working tree as it
# is, without the files git ignores.
#
#   linux/packaging/build_deb.sh [output folder]      default: dist/
#
# Build dependencies: apt-get build-dep ./linux/packaging   (as root)
# DEB_BUILD_OPTIONS=nocheck skips the tests.
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
mkdir -p "${1:-$root/dist}"
out=$(cd "${1:-$root/dist}" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

version=$(sed -n 's/^project(WinStellar .*VERSION \([0-9.]*\)).*/\1/p' "$root/CMakeLists.txt")
[ -n "$version" ] || { echo "no version in CMakeLists.txt" >&2; exit 1; }
. /etc/os-release
# Sorts below a plain 1.0.0-1, and tells the packages of two distributions apart.
package_version="$version-1~$ID$VERSION_ID"

cd "$root"
FITS_GIT_SHA=$(git rev-parse --short=8 HEAD)
FITS_GIT_DIRTY=0
[ -z "$(git status --porcelain)" ] || FITS_GIT_DIRTY=1
SOURCE_DATE_EPOCH=$(git log -1 --format=%ct)
export FITS_GIT_SHA FITS_GIT_DIRTY SOURCE_DATE_EPOCH

source=$work/nuxstellar-$version
mkdir "$source"
git ls-files -z --cached --others --exclude-standard | tar --create --null --files-from=- | tar --extract --directory="$source"
cp -r linux/packaging/debian "$source/debian"
cat > "$source/debian/changelog" <<END
nuxstellar ($package_version) ${VERSION_CODENAME:-unstable}; urgency=medium

  * Release notes: https://github.com/caelo-works/winstellar/releases

 -- Caelo Works <contact@caelo.works>  $(date -u -R -d "@$SOURCE_DATE_EPOCH")
END

cd "$source"
export DEB_BUILD_OPTIONS="noautodbgsym ${DEB_BUILD_OPTIONS:-}"
dpkg-buildpackage --build=binary --no-sign
cp "$work"/*.deb "$out/"
ls -l "$out"
