#!/bin/bash
# Install a .deb on a bare system, use everything it brings, and remove it.
# Meant for a throwaway container: runs as root and installs packages.
#
#   linux/packaging/test_deb.sh <package.deb>
set -euo pipefail
deb=$(realpath "$1")
export LANG=C.UTF-8 DEBIAN_FRONTEND=noninteractive HOME=/tmp/home XDG_RUNTIME_DIR=/tmp/run QT_QPA_PLATFORM=offscreen
mkdir -p "$HOME" "$XDG_RUNTIME_DIR" /tmp/t
step() { echo "--- $*"; }

step "a frame to open"
cat > /tmp/t/make.pl <<'END'
my ($w, $h) = (400, 300);
my @cards = (["SIMPLE", "T"], ["BITPIX", 16], ["NAXIS", 2], ["NAXIS1", $w], ["NAXIS2", $h],
             ["BZERO", 32768], ["OBJECT", "'M 31    '"], ["EXPTIME", "300.5"], ["CCD-TEMP", "-10.0"]);
my $head = join "", map { sprintf "%-80s", sprintf("%-8s= %20s", @$_) } @cards;
$head .= sprintf "%-80s", "END";
$head .= " " x (-length($head) % 2880);
srand 1;
my @stars = map { [20 + rand($w - 40), 20 + rand($h - 40)] } 1 .. 30;
my @px = map { 1000 + rand 60 } 1 .. $w * $h;
for my $s (@stars) {
    for my $y (int($s->[1]) - 9 .. int($s->[1]) + 9) {
        for my $x (int($s->[0]) - 9 .. int($s->[0]) + 9) {
            $px[$y * $w + $x] += 20000 * exp(-(($x - $s->[0])**2 + ($y - $s->[1])**2) / 8);
        }
    }
}
my $data = pack "s>*", map { int($_ > 65535 ? 65535 : $_) - 32768 } @px;
$data .= "\0" x (-length($data) % 2880);
binmode STDOUT;
print $head, $data;
END
perl /tmp/t/make.pl > /tmp/t/light.fits

step "install"
apt-get update -qq
dpkg --get-selections | cut -f1 | sort > /tmp/t/before
# No recommended packages: the ones it depends on have to be enough.
apt-get install -y -qq --no-install-recommends "$deb" > /tmp/t/install.log 2>&1 || { tail -30 /tmp/t/install.log; exit 1; }
dpkg --get-selections | cut -f1 | sort > /tmp/t/after
echo "$(comm -13 /tmp/t/before /tmp/t/after | wc -l) packages added"
if comm -13 /tmp/t/before /tmp/t/after | grep -E '^(nautilus|nemo|caja|dolphin|libkf6|libgtk-)'; then
    echo "a file manager or its libraries came along"; exit 1
fi
arch=$(dpkg --print-architecture)
[ "$(dpkg-query -W -f '${Architecture}' nuxstellar)" = "$arch" ]

step "viewer"
nuxstellar --version
nuxstellar --check /tmp/t/light.fits | tee /tmp/t/check
grep -q '^OK 400x300' /tmp/t/check
for f in jpg png tif fits; do
    nuxstellar --export $f /tmp/t/light.fits /tmp/t/out.$f
    test -s /tmp/t/out.$f
done
# The window itself, for as long as it stays up.
code=0
timeout 8 nuxstellar /tmp/t/light.fits > /tmp/t/window.log 2>&1 || code=$?
[ $code = 124 ] || { echo "the window closed with code $code"; cat /tmp/t/window.log; exit 1; }

step "thumbnailer"
nuxstellar-thumbnailer -s 128 /tmp/t/light.fits /tmp/t/thumb.png
[ "$(head -c 4 /tmp/t/thumb.png | tail -c 3)" = PNG ]

step "columns"
printf '/tmp/t/light.fits\0' | /usr/libexec/nuxstellar-columns --measure > /tmp/t/columns
grep -q 'M 31' /tmp/t/columns
grep -q '300.50' /tmp/t/columns

step "file manager modules"
# What each lacks here has to be what its file manager brings.
for m in $(dpkg -L nuxstellar | grep '\.so$'); do
    missing=$(ldd "$m" | sed -n 's/^\s*\(\S*\) => not found/\1/p' | tr '\n' ' ')
    echo "$(basename "$m"): not here: ${missing:-nothing}"
    for lib in $missing; do
        case $lib in
            libnautilus-extension.so.4|libnemo-extension.so.1|libcaja-extension.so.1|libKF6*|libgtk-3.so.0|libg*.so.*|libpango*|libcairo*|libatk*|libharfbuzz*) ;;
            *) echo "unexpected: $lib"; exit 1 ;;
        esac
    done
done

step "desktop integration"
apt-get install -y -qq --no-install-recommends desktop-file-utils shared-mime-info xdg-utils > /dev/null 2>&1
desktop-file-validate /usr/share/applications/works.caelo.NuxStellar.desktop
grep -q 'image/x-xisf=.*works.caelo.NuxStellar.desktop' /usr/share/applications/mimeinfo.cache
grep -q '\*\.xisf' /usr/share/mime/globs

step "remove"
dpkg -L nuxstellar | while read -r f; do [ -d "$f" ] || echo "$f"; done > /tmp/t/files
apt-get purge -y -qq nuxstellar > /dev/null 2>&1
while read -r f; do [ ! -e "$f" ] || { echo "left behind: $f"; exit 1; }; done < /tmp/t/files
echo "OK $(basename "$deb")"
