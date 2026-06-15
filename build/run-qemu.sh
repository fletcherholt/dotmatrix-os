#!/bin/sh
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ISO="$(ls -t "$ROOT"/build/out/*.iso 2>/dev/null | head -1)"
[ -n "$ISO" ] || { echo "No ISO found. Run build/build.sh first."; exit 1; }
echo "Booting $ISO (emulated x86_64, no KVM on mac, expect slow boot)"
exec qemu-system-x86_64 \
    -m 2048 -smp 2 -accel tcg \
    -vga virtio \
    -usb -device usb-tablet \
    -cdrom "$ISO" \
    -boot d
