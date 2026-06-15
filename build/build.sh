#!/bin/sh
set -e

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ALPINE_VER="3.20"
MIRROR="http://dl-cdn.alpinelinux.org/alpine/v${ALPINE_VER}"

echo "==> [1/2] Compiling agent + dashboard for x86_64 (musl)"
docker run --rm --platform linux/amd64 -v "$ROOT":/src -w /src alpine:${ALPINE_VER} sh -c '
set -e
apk add -q build-base linux-headers
mkdir -p build/staging
cc -O2 -Wall agent/agent.c -o build/staging/dm-agent -static
cc -O2 -Wall dashboard/dashboard.c dashboard/backend_fb.c -o build/staging/dm-dashboard -static -lm
cp config/dashboard.conf build/staging/dashboard.conf
echo "    binaries:"; ls -la build/staging
'

echo "==> [2/2] Building hybrid BIOS+UEFI ISO via Alpine mkimage (emulated x86_64, slow)"
echo "    (reusing package cache; set DM_CLEAN=1 to force a full rebuild)"
[ -n "$DM_CLEAN" ] && rm -rf "$ROOT"/build/cache
rm -rf "$ROOT"/build/out
docker run --rm --privileged --platform linux/amd64 -v "$ROOT":/work -w /work alpine:${ALPINE_VER} sh -c "
set -e
apk add -q alpine-sdk alpine-conf apk-tools xorriso squashfs-tools \
    syslinux grub grub-efi grub-bios mtools dosfstools mkinitfs git e2fsprogs doas

git config --global --add safe.directory '*' || true
if [ ! -d /work/build/aports/.git ]; then
    git clone --depth 1 -b ${ALPINE_VER}-stable https://gitlab.alpinelinux.org/alpine/aports.git /work/build/aports
fi

cp /work/build/mkimg.dotmatrix.sh /work/build/genapkovl-dotmatrix.sh /work/build/aports/scripts/

mkdir -p /work/build/keys /root/.abuild
if [ ! -f /work/build/keys/dotmatrix.rsa ]; then
    export PACKAGER='DotMatrix <dotmatrix@local>'
    abuild-keygen -a -n
    g=\$(ls -1 /root/.abuild/*.rsa 2>/dev/null | grep -v '[.]pub\$' | head -1)
    cp \"\$g\" /work/build/keys/dotmatrix.rsa
    cp \"\$g.pub\" /work/build/keys/dotmatrix.rsa.pub
    echo '    generated persistent signing key'
fi
cp /work/build/keys/dotmatrix.rsa /root/.abuild/dotmatrix.rsa
cp /work/build/keys/dotmatrix.rsa.pub /root/.abuild/dotmatrix.rsa.pub
export PACKAGER_PRIVKEY=/root/.abuild/dotmatrix.rsa
export PACKAGER_PUBKEY=/root/.abuild/dotmatrix.rsa.pub
cp -f /root/.abuild/dotmatrix.rsa.pub /etc/apk/keys/
echo \"    signing key: \$PACKAGER_PRIVKEY (persistent)\"

export DM_ASSETS=/work/build/staging
mkdir -p /work/build/out /work/build/cache
cd /work/build/aports/scripts
sh mkimage.sh \
    --tag 1.0 \
    --hostkeys \
    --profile dotmatrix \
    --outdir /work/build/out \
    --workdir /work/build/cache \
    --arch x86_64 \
    --repository ${MIRROR}/main \
    --repository ${MIRROR}/community

echo '==> Verifying on-media APKINDEX is signed'
iso=\$(ls /work/build/out/*.iso)
mkdir -p /vm && mount -o loop \"\$iso\" /vm
if tar tzf /vm/apks/x86_64/APKINDEX.tar.gz | grep -q SIGN; then
    echo \"    OK: index signed -> \$(tar tzf /vm/apks/x86_64/APKINDEX.tar.gz | grep SIGN)\"
else
    echo '    FATAL: APKINDEX still unsigned'; exit 1
fi
umount /vm
"

echo
echo "==> Done. Output:"
ls -la "$ROOT"/build/out/*.iso
echo
echo "Boot test:  build/run-qemu.sh"
echo "Write USB:  sudo dd if=build/out/<iso> of=/dev/diskN bs=4m  (then boot target, run dm-install to overwrite its disk)"
