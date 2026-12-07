#!/usr/bin/env bash
set -euo pipefail

WS="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DEV="${1:-/dev/sdb}"
ISO_ROOT="$WS/work/iso_root"
REFIND_SRC="$WS/overlays/boot/refind.conf"

BLK_NAME="$(basename "$DEV")"
MODEL="$(cat "/sys/block/$BLK_NAME/device/model" 2>/dev/null || true)"
echo "Target device: $DEV (model: '$MODEL')"

case "$MODEL" in
    *v220w*|*USB*|*Flash*) ;;
    *)
        if [ "$BLK_NAME" != "sdb" ]; then
            echo "Refusing to format unexpected device $DEV ($MODEL)" >&2
            exit 1
        fi
        ;;
esac

[ -d "$ISO_ROOT/lineage" ] || { echo "Missing $ISO_ROOT/lineage" >&2; exit 1; }

docker run --rm --privileged -v /dev:/dev -v "$ISO_ROOT:/src:ro" -v "$REFIND_SRC:/refind.conf:ro" alpine sh -c "
  set -eu
  apk add --no-cache parted dosfstools e2fsprogs util-linux >/dev/null 2>&1

  echo '[1/5] Wiping ISO9660/hybrid signatures on $DEV...'
  umount ${DEV}1 2>/dev/null || true
  umount ${DEV}2 2>/dev/null || true
  umount ${DEV}3 2>/dev/null || true
  wipefs -a $DEV || true
  dd if=/dev/zero of=$DEV bs=1M count=4 conv=fsync 2>/dev/null

  echo '[2/5] Creating MBR partition table (512M FAT32 boot + ext4 system/data)...'
  parted -s $DEV mklabel msdos
  parted -s $DEV mkpart primary fat32 1MiB 513MiB
  parted -s $DEV set 1 boot on
  parted -s $DEV mkpart primary ext4 513MiB 100%
  partprobe $DEV || true
  sleep 2
  ls -la ${DEV}*

  echo '[3/5] Formatting ${DEV}1 (FAT32 LINEAGE_PC) and ${DEV}2 (ext4 LINEAGE_DATA)...'
  mkfs.vfat -F 32 -n LINEAGE_PC ${DEV}1
  mkfs.ext4 -F -L LINEAGE_DATA ${DEV}2

  echo '[4/5] Copying UEFI rEFInd, GRUB, kernels, and initrd to ${DEV}1 (FAT32)...'
  mkdir -p /mnt/u1 /mnt/u2
  trap 'sync; umount /mnt/u1 2>/dev/null || true; umount /mnt/u2 2>/dev/null || true' EXIT
  mount -t vfat -o rw,async,noatime,nodiratime ${DEV}1 /mnt/u1
  cp -r /src/EFI /mnt/u1/
  grep -v 'volume \"LINEAGE_PC\"' /refind.conf > /mnt/u1/EFI/BOOT/refind.conf
  cp -r /src/boot /mnt/u1/
  mkdir -p /mnt/u1/lineage
  cp /src/lineage/kernel /src/lineage/kernel-6.18 /src/lineage/kernel-pc-stock /src/lineage/initrd.img /src/lineage/refind_linux.conf /mnt/u1/lineage/
  ls -lh /mnt/u1/EFI/BOOT/BOOTX64.EFI /mnt/u1/lineage/

  echo '[5/5] Copying system.img and full live payload to ${DEV}2 (ext4)...'
  mount -t ext4 -o rw,noatime ${DEV}2 /mnt/u2
  cp -r /src/boot /mnt/u2/
  mkdir -p /mnt/u2/lineage
  cp -a /src/lineage/. /mnt/u2/lineage/
  echo 'Syncing all buffers to USB flash drive...'
  sync
  df -h /mnt/u1 /mnt/u2
  ls -lh /mnt/u2/lineage/
  umount /mnt/u1
  umount /mnt/u2
  echo 'USB FLASH DRIVE READY!'
"
