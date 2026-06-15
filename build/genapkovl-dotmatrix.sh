#!/bin/sh -e

HOSTNAME="$1"
if [ -z "$HOSTNAME" ]; then
	echo "usage: $0 hostname"
	exit 1
fi

DM_ASSETS="${DM_ASSETS:-/dm-assets}"

cleanup() {
	rm -rf "$tmp"
}

makefile() {
	OWNER="$1"
	PERMS="$2"
	FILENAME="$3"
	cat > "$FILENAME"
	chown "$OWNER" "$FILENAME"
	chmod "$PERMS" "$FILENAME"
}

rc_add() {
	mkdir -p "$tmp"/etc/runlevels/"$2"
	ln -sf /etc/init.d/"$1" "$tmp"/etc/runlevels/"$2"/"$1"
}

tmp="$(mktemp -d)"
trap cleanup EXIT

mkdir -p "$tmp"/etc "$tmp"/root "$tmp"/usr/local/bin
makefile root:root 0644 "$tmp"/etc/hostname <<EOF
$HOSTNAME
EOF

mkdir -p "$tmp"/etc/network
makefile root:root 0644 "$tmp"/etc/network/interfaces <<EOF
auto lo
iface lo inet loopback

auto eth0
iface eth0 inet dhcp
EOF

mkdir -p "$tmp"/etc/apk
makefile root:root 0644 "$tmp"/etc/apk/world <<EOF
alpine-base
util-linux
agetty
eudev
kbd
avahi
avahi-tools
dbus
linux-firmware-none
linux-firmware-i915
linux-firmware-amdgpu
linux-lts
alpine-conf
e2fsprogs
e2fsprogs-extra
dosfstools
sfdisk
gptfdisk
parted
syslinux
mkinitfs
chrony
EOF

makefile root:root 0644 "$tmp"/etc/inittab <<EOF
::sysinit:/sbin/openrc sysinit
::sysinit:/sbin/openrc boot
::wait:/sbin/openrc default

tty1::respawn:/sbin/agetty --autologin root --noclear 38400 tty1 linux
tty2::respawn:/sbin/getty 38400 tty2
tty3::respawn:/sbin/getty 38400 tty3
ttyS0::respawn:/sbin/getty -L 115200 ttyS0 vt100

::ctrlaltdel:/sbin/reboot
::shutdown:/sbin/openrc shutdown
EOF

mkdir -p "$tmp"/etc/dotmatrix
install -m 0644 "$DM_ASSETS"/dashboard.conf "$tmp"/etc/dotmatrix/dashboard.conf

mkdir -p "$tmp"/usr/local/bin
install -m 0755 "$DM_ASSETS"/dm-agent "$tmp"/usr/local/bin/dm-agent
install -m 0755 "$DM_ASSETS"/dm-dashboard "$tmp"/usr/local/bin/dm-dashboard

makefile root:root 0755 "$tmp"/usr/local/bin/dm-launch <<'EOF'
#!/bin/sh
export HOME=/root
dmesg -n 1 2>/dev/null
if grep -qw dminstall /proc/cmdline 2>/dev/null; then
	d=$(sed -n 's/.*dminstall=\([^ ]*\).*/\1/p' /proc/cmdline)
	if [ -n "$d" ]; then
		echo "DotMatrix: auto-installing to /dev/$d ..." > /dev/console
		DM_TARGET="$d" DM_YES=1 /usr/local/bin/dm-install > /dev/console 2>&1
		poweroff
		exit 0
	fi
fi
setterm -blank 0 -powersave off 2>/dev/null </dev/tty1 >/dev/tty1
for i in $(seq 1 100); do
	[ -e /dev/fb0 ] && break
	sleep 0.1
done
while true; do
	/usr/local/bin/dm-dashboard
	sleep 2
done
EOF

makefile root:root 0755 "$tmp"/usr/local/bin/dm-config <<'EOF'
#!/bin/sh
CONF=/etc/dotmatrix/dashboard.conf
cur() { grep "^$1" "$CONF" 2>/dev/null | head -1 | cut -d= -f2- | tr -d ' '; }
echo "=== DOTMATRIX CONFIG ==="
echo
printf "Show stats from which host? IP/hostname, or LOCAL for this machine [%s]: " "$(cur remote_host)"
read h
if [ -n "$h" ]; then
	case "$h" in LOCAL|local) h=127.0.0.1 ;; esac
	sed -i "s|^remote_host.*|remote_host = $h|" "$CONF"
fi
printf "Clock format 12 or 24 hour? [current %sh]: " "$([ "$(cur clock_24h)" = 0 ] && echo 12 || echo 24)"
read c
case "$c" in
	12) sed -i 's|^clock_24h.*|clock_24h = 0|' "$CONF" ;;
	24) sed -i 's|^clock_24h.*|clock_24h = 1|' "$CONF" ;;
esac
command -v lbu >/dev/null 2>&1 && lbu commit -d 2>/dev/null || true
pkill -x dm-dashboard 2>/dev/null || true
echo "Saved and applied."
EOF

makefile root:root 0755 "$tmp"/usr/local/bin/dm-install <<'EOF'
#!/bin/sh
[ -n "$DM_TRACE" ] && set -x
echo "=== DOTMATRIX DISK INSTALLER ==="
echo "This OVERWRITES the chosen disk and installs DotMatrix permanently."
echo
disk="$1"
[ -z "$disk" ] && disk="$DM_TARGET"
if [ -z "$disk" ]; then
	echo "Detected disks:"
	for d in /sys/block/*; do
		n=$(basename "$d")
		case "$n" in loop*|ram*|sr*|fd*) continue ;; esac
		sz=$(awk '{printf "%.1fG", $1*512/1073741824}' "$d/size" 2>/dev/null)
		model=$(cat "$d/device/model" 2>/dev/null | tr -s ' ')
		echo "  /dev/$n  $sz  $model"
	done
	echo
	printf "Target disk to ERASE (e.g. sda): "
	read disk
fi
[ -b "/dev/$disk" ] || { echo "No such disk: /dev/$disk"; exit 1; }
if [ "$DM_YES" != "1" ]; then
	printf "Type ERASE to wipe /dev/%s and install DotMatrix: " "$disk"
	read confirm
	[ "$confirm" = "ERASE" ] || { echo "Aborted."; exit 1; }
fi
lbu include /usr/local/bin /etc/dotmatrix /root/.profile \
	/etc/init.d/dm-agent /etc/init.d/dm-discover 2>/dev/null
export ERASE_DISKS="/dev/$disk"
[ -d /sys/firmware/efi ] || export BOOTLOADER=syslinux
setup-disk -m sys "/dev/$disk"
rc=$?
[ "$rc" = 0 ] || { echo "Install FAILED rc=$rc"; exit 1; }
echo
echo "Install complete. Remove the USB stick and reboot."
EOF

makefile root:root 0644 "$tmp"/root/.profile <<'EOF'
if [ "$(tty)" = "/dev/tty1" ]; then
	exec /usr/local/bin/dm-launch
fi
EOF

makefile root:root 0755 "$tmp"/usr/local/bin/dm-discover <<'EOF'
#!/bin/sh
mkdir -p /run/dotmatrix
: > /run/dotmatrix/remote
while true; do
	ip=$(avahi-browse -rtp _dotmatrix._tcp 2>/dev/null \
		| awk -F';' '$1=="=" && $3=="IPv4" {print $8; exit}')
	if [ -n "$ip" ]; then echo "$ip" > /run/dotmatrix/remote; else : > /run/dotmatrix/remote; fi
	sleep 5
done
EOF

mkdir -p "$tmp"/etc/init.d
makefile root:root 0755 "$tmp"/etc/init.d/dm-agent <<'EOF'
#!/sbin/openrc-run
name="dm-agent"
description="DotMatrix stats agent"
command="/usr/local/bin/dm-agent"
command_background="yes"
pidfile="/run/dm-agent.pid"
output_log="/var/log/dm-agent.log"
error_log="/var/log/dm-agent.log"

depend() {
	after net
}
EOF

makefile root:root 0755 "$tmp"/etc/init.d/dm-discover <<'EOF'
#!/sbin/openrc-run
name="dm-discover"
description="DotMatrix remote-agent discovery (mDNS)"
command="/usr/local/bin/dm-discover"
command_background="yes"
pidfile="/run/dm-discover.pid"

depend() {
	need avahi-daemon
	after net
}
EOF

rc_add devfs sysinit
rc_add dmesg sysinit
rc_add mdev sysinit
rc_add hwdrivers sysinit
rc_add modloop sysinit

rc_add hwclock boot
rc_add modules boot
rc_add sysctl boot
rc_add hostname boot
rc_add bootmisc boot
rc_add syslog boot
rc_add networking boot

rc_add udev sysinit
rc_add udev-trigger sysinit
rc_add udev-settle sysinit

rc_add dbus default
rc_add avahi-daemon default
rc_add dm-agent default
rc_add dm-discover default
rc_add chronyd default

rc_add mount-ro shutdown
rc_add killprocs shutdown
rc_add savecache shutdown

tar -c -C "$tmp" etc root usr | gzip -9n > "$HOSTNAME".apkovl.tar.gz
