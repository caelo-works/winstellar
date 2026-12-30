#!/bin/bash
# Install NuxStellar from an apt repository, the way its page tells users to.
# Meant for a throwaway container: runs as root and installs packages.
#
#   linux/packaging/test_apt_repo.sh <folder made by build_apt_repo.sh, or its URL>
set -euo pipefail
export LANG=C.UTF-8 DEBIAN_FRONTEND=noninteractive
step() { echo "--- $*"; }
# Without this option, apt-get reports success even when a repository fails.
update() { apt-get update -qq -o APT::Update::Error-Mode=any "$@"; }

step "tools"
update
apt-get install -y -qq --no-install-recommends wget ca-certificates python3 > /dev/null 2>&1
. /etc/os-release
suite=${UBUNTU_CODENAME:-$VERSION_CODENAME}
source=/etc/apt/sources.list.d/nuxstellar.sources
case $1 in
    http*) url=$1 ;;
    *)
        url=http://localhost:8099
        python3 -m http.server --directory "$1" 8099 > /tmp/server.log 2>&1 &
        server=$!
        trap 'kill $server' EXIT
        for _ in $(seq 50); do wget -q --spider "$url/nuxstellar.gpg" && break; sleep 0.1; done ;;
esac

step "add the repository"
wget -q -O /etc/apt/keyrings/nuxstellar.gpg "$url/nuxstellar.gpg"
wget -q -O $source "$url/$suite.sources"
sed -i "s#^URIs: .*#URIs: $url#" $source

step "another key is refused"
sed "s#^Signed-By: .*#Signed-By: $(ls /usr/share/keyrings/"$ID"-archive-keyring.* | head -1)#" $source > /tmp/right.sources
mv $source /tmp/kept.sources; mv /tmp/right.sources $source
if update > /tmp/refused.log 2>&1; then echo "accepted with the wrong key"; exit 1; fi
grep -m1 -iE 'NO_PUBKEY|Missing key' /tmp/refused.log
mv /tmp/kept.sources $source

step "nothing to say about a 32-bit architecture"
mkdir /tmp/only; cp $source /tmp/only/
dpkg --add-architecture i386
apt -o quiet=0 -o Dir::Etc::sourcelist=/dev/null -o Dir::Etc::sourceparts=/tmp/only update > /tmp/notices.log 2>&1
dpkg --remove-architecture i386
if grep i386 /tmp/notices.log; then exit 1; fi

step "install"
update
apt-get install -y -qq --no-install-recommends nuxstellar > /tmp/install.log 2>&1 || { tail -30 /tmp/install.log; exit 1; }
apt-cache policy nuxstellar
apt-cache policy nuxstellar | grep -qF "$url $suite/main"
[ "$(dpkg-query -W -f '${Version}' nuxstellar)" = "$(apt-cache show nuxstellar | sed -n 's/^Version: //p' | sort -V | tail -1)" ]
nuxstellar --version

step "remove"
apt-get purge -y -qq nuxstellar > /dev/null 2>&1
echo "OK $suite $(dpkg --print-architecture)"
