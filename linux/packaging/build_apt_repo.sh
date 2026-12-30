#!/bin/bash
# Make a signed apt repository, as a folder of static files, from .deb files.
#
#   APT_SIGNING_KEY=<armored secret key> \
#       linux/packaging/build_apt_repo.sh <folder of .deb> <output folder>
#
# APT_URL is where the folder will be served. Needs apt-utils and gpg.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
debs=$(cd "$1" && pwd)
url=${APT_URL:-https://apt.winstellar.fr}
: "${APT_SIGNING_KEY:?the secret key that signs the repository}"
mkdir "$2"   # Never on top of an older one: its files would stay.
out=$(cd "$2" && pwd)

GNUPGHOME=$(mktemp -d)
export GNUPGHOME
trap 'gpgconf --kill all; rm -rf "$GNUPGHOME"' EXIT
gpg --batch --quiet --import <<< "$APT_SIGNING_KEY"
[ "$(gpg --batch --list-secret-keys --with-colons | grep -c '^sec')" = 1 ] || { echo "expected one secret key" >&2; exit 1; }

# One suite per distribution, as each has its own build of the package.
while IFS= read -r -d '' deb; do
    version=$(dpkg-deb -f "$deb" Version)
    case $version in
        *~ubuntu26.04) suite=resolute ;;
        *~debian13)    suite=trixie ;;
        *) echo "no suite for $deb ($version)" >&2; exit 1 ;;
    esac
    mkdir -p "$out/pool/$suite"
    file=$out/pool/$suite/$(dpkg-deb -f "$deb" Package)_${version%~*}_$(dpkg-deb -f "$deb" Architecture).deb
    [ ! -e "$file" ] || { echo "$deb: this version is already there" >&2; exit 1; }
    cp "$deb" "$file"
done < <(find "$debs" -name '*.deb' -print0)

cd "$out"
for suite in resolute trixie; do
    [ -d "pool/$suite" ] || { echo "no package for $suite" >&2; exit 1; }
    for arch in amd64 arm64; do
        index=dists/$suite/main/binary-$arch
        mkdir -p "$index"
        apt-ftparchive --arch "$arch" packages "pool/$suite" > "$index/Packages"
        [ -s "$index/Packages" ] || { echo "no $arch package for $suite" >&2; exit 1; }
        gzip --best --no-name --keep "$index/Packages"
        # A second copy named after its content: a cache that still has the
        # previous index cannot serve it in place of the new one.
        for file in "$index/Packages" "$index/Packages.gz"; do
            for sum in SHA256 SHA512; do
                mkdir -p "$index/by-hash/$sum"
                cp "$file" "$index/by-hash/$sum/$("${sum,,}sum" "$file" | cut -d' ' -f1)"
            done
        done
    done
    release=$(apt-ftparchive \
        -o APT::FTPArchive::Release::Origin=NuxStellar \
        -o APT::FTPArchive::Release::Label=NuxStellar \
        -o APT::FTPArchive::Release::Suite=$suite \
        -o APT::FTPArchive::Release::Codename=$suite \
        -o APT::FTPArchive::Release::Components=main \
        -o APT::FTPArchive::Release::Architectures="amd64 arm64" \
        -o APT::FTPArchive::Release::Acquire-By-Hash=yes \
        release "dists/$suite")
    echo "$release" | gpg --batch --clearsign --output "dists/$suite/InRelease"

    # The 32-bit architectures some systems add, for Wine or Steam, are not
    # here: without the last line, apt says so at every update.
    cat > "$suite.sources" <<END
Types: deb
URIs: $url
Suites: $suite
Components: main
Signed-By: /etc/apt/keyrings/nuxstellar.gpg
Architectures-Remove: i386 armhf
END
done
gpg --batch --export --output nuxstellar.gpg
sed "s#@APT_URL@#$url#g" "$here/apt_index.html.in" > index.html
du -sh "$out"
