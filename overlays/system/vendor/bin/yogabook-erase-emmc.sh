#!/system/bin/sh
# Erase Lenovo Yoga Book internal eMMC (ACPI 80860F14:00) and create a clean
# UEFI GPT layout (512 MiB FAT32 LINEAGE_ESP + remaining space ext4 LINEAGE_PC)
# ready for PcInstaller ("Install LineageOS").
set -eu

if [ "${1:-}" != "--confirm" ]; then
    echo "Usage: $0 --confirm"
    echo "WARNING: This will ERASE ALL DATA on the Yoga Book internal eMMC (80860F14:00)!"
    exit 1
fi

/system/bin/setprop debug.yogabook.erase_emmc_status "running" 2>/dev/null || true

EMMC_DEV=""
for d in /sys/devices/pci0000:00/80860F14:00/mmc_host/*/mmc*/block/mmcblk*; do
    [ -e "$d" ] || continue
    case "$(basename "$d")" in
        mmcblk[0-9]) EMMC_DEV="$(basename "$d")"; break ;;
    esac
done

if [ -z "$EMMC_DEV" ] || [ ! -b "/dev/block/$EMMC_DEV" ]; then
    echo "ERROR: Could not locate internal Yoga Book eMMC (80860F14:00)."
    /system/bin/setprop debug.yogabook.erase_emmc_status "error:no_emmc" 2>/dev/null || true
    exit 1
fi

echo "Found internal eMMC: /dev/block/$EMMC_DEV ($(cat /sys/block/$EMMC_DEV/size) sectors)"

for mnt in /dev/block/${EMMC_DEV}p*; do
    [ -b "$mnt" ] && umount "$mnt" 2>/dev/null || true
done

/system/bin/sgdisk --zap-all "/dev/block/$EMMC_DEV"
/system/bin/sgdisk \
    -n 1:2048:+512M -t 1:EF00 -c 1:LINEAGE_ESP \
    -n 2:0:0        -t 2:8300 -c 2:LINEAGE_PC \
    "/dev/block/$EMMC_DEV"

/system/bin/blockdev --rereadpt "/dev/block/$EMMC_DEV" || true
sleep 2

P1="/dev/block/${EMMC_DEV}p1"
P2="/dev/block/${EMMC_DEV}p2"
[ -b "$P1" ] && [ -b "$P2" ] || { echo "ERROR: Partitions $P1 / $P2 not present after rereadpt"; /system/bin/setprop debug.yogabook.erase_emmc_status "error:no_parts" 2>/dev/null || true; exit 1; }

/system/bin/newfs_msdos -F 32 -L LINEAGE_ESP "$P1"
/system/bin/mke2fs -t ext4 -F -L LINEAGE_PC "$P2"
sync
/system/bin/setprop debug.yogabook.erase_emmc_status "done:${EMMC_DEV}" 2>/dev/null || true

echo "SUCCESS: Internal eMMC /dev/block/$EMMC_DEV erased and formatted:"
echo "  $P1 -> 512 MiB FAT32 (LINEAGE_ESP)"
echo "  $P2 -> ext4 (LINEAGE_PC)"
echo "Now open 'Install LineageOS' and select LINEAGE_PC."
