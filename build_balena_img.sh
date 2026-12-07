#!/usr/bin/env bash
set -euo pipefail

WS="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ISO_ROOT="$WS/work/iso_root"
REFIND_SRC="$WS/overlays/boot/refind.conf"
OUT_IMG="$WS/out/lineage-pc-24.0-yogabook-gapps-balena.img"

[ -f "$ISO_ROOT/lineage/system.img" ] || { echo "Missing $ISO_ROOT/lineage/system.img" >&2; exit 1; }
[ -f "$ISO_ROOT/lineage/grubx64.efi" ] || { echo "Missing $ISO_ROOT/lineage/grubx64.efi" >&2; exit 1; }

PAYLOAD_MB=$(du -s --block-size=1M "$ISO_ROOT/lineage" | awk '{print $1}')
BOOT_MB=$(du -s --block-size=1M "$ISO_ROOT/boot" | awk '{print $1}')
ESP_MB=128
# 128 MiB FAT32 ESP + ext4 payload + 700 MiB ext4 metadata/journal/headroom
TOTAL_MB=$((1 + ESP_MB + PAYLOAD_MB + BOOT_MB + 700))

echo "==> Creating BalenaEtcher-flashable MBR disk image: $OUT_IMG (${TOTAL_MB} MiB)"
rm -f "$OUT_IMG" "$OUT_IMG.sha256"
truncate -s "${TOTAL_MB}M" "$OUT_IMG"

docker run --rm --privileged -v /dev:/dev \
    -v "$ISO_ROOT:/src:ro" \
    -v "$REFIND_SRC:/refind.conf:ro" \
    -v "$WS/out:/out" alpine sh -c '
  set -eu
  apk add --no-cache parted dosfstools e2fsprogs util-linux >/dev/null 2>&1

  IMG="/out/lineage-pc-24.0-yogabook-gapps-balena.img"
  parted -s "$IMG" mklabel msdos
  parted -s "$IMG" mkpart primary fat32 1MiB 129MiB
  parted -s "$IMG" set 1 boot on
  parted -s "$IMG" mkpart primary ext4 129MiB 100%

  LOOP=$(losetup -f --show -P "$IMG")
  echo "Attached $IMG to $LOOP"
  mkdir -p /mnt/p1 /mnt/p2
  trap "sync; umount /mnt/p1 2>/dev/null || true; umount /mnt/p2 2>/dev/null || true; losetup -d $LOOP 2>/dev/null || true" EXIT

  mkfs.vfat -F 32 -n LINEAGE_PC "${LOOP}p1"
  mkfs.ext4 -F -m 1 -L LINEAGE_DATA "${LOOP}p2"

  mount -t vfat -o rw,noatime "${LOOP}p1" /mnt/p1
  cp -r /src/EFI /mnt/p1/
  grep -v '\''volume "LINEAGE_PC"'\'' /refind.conf > /mnt/p1/EFI/BOOT/refind.conf
  cp -r /src/boot /mnt/p1/
  mkdir -p /mnt/p1/lineage
  cp /src/lineage/kernel /src/lineage/kernel-6.18 /src/lineage/kernel-pc-stock /src/lineage/initrd.img /src/lineage/refind_linux.conf /mnt/p1/lineage/
  sync
  df -h /mnt/p1
  umount /mnt/p1

  mount -t ext4 -o rw,noatime "${LOOP}p2" /mnt/p2
  cp -r /src/boot /mnt/p2/
  mkdir -p /mnt/p2/lineage
  # Copy ALL /lineage files (including grubx64.efi, shimx64.efi, mmx64.efi, .der, grub-pc/) so PcInstaller can install to eMMC
  cp -a /src/lineage/. /mnt/p2/lineage/
  sync
  df -h /mnt/p2
  ls -lh /mnt/p2/lineage/
  umount /mnt/p2
  losetup -d "$LOOP"

  echo "=== Partition Table Verification ==="
  fdisk -l "$IMG"
'

sha256sum "$OUT_IMG" > "$OUT_IMG.sha256"
ls -lh "$OUT_IMG" "$OUT_IMG.sha256"
cat "$OUT_IMG.sha256"
echo "DONE! Ready to flash via BalenaEtcher: $OUT_IMG"
