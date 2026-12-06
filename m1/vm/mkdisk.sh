#!/bin/bash
# Runs INSIDE the Tahoe VM: builds the static test "launchd" and an HFS+ disk image from ~/rdroot.
# Usage: mkdisk.sh [SIZE_MB]   (8 = RAM disk, 64 = virtio-blk disk); copy ~/disk.dmg to m1/out/ afterwards.
set -e
cd ~
clang -target x86_64-apple-macos12 -ffreestanding -fno-stack-protector -O1 -nostdlib -static -Wl,-e,_start -Wl,-no_uuid -o rdroot/sbin/launchd init.c
rm -f disk.dmg
hdiutil create -size ${1:-8}m -fs HFS+ -volname xnulinux -srcfolder rdroot -format UDRW -layout NONE disk.dmg
