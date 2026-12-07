#!/bin/sh
set -eu

SRC_DIR="${1:-/mnt/src/lineage}"
EFI_SRC="/emmc_install/efi_boot"
REFIND_EMMC="/emmc_install/refind-emmc.conf"
GRUB_EMMC="/emmc_install/grub-emmc.cfg"
REFIND_LINUX_EMMC="/emmc_install/refind_linux-emmc.conf"

# Reduce kernel console log spam while showing clear install progress on tty0
if [ -w /proc/sys/kernel/printk ]; then
    echo "1 4 1 7" > /proc/sys/kernel/printk 2>/dev/null || true
fi

clear 2>/dev/null || printf '\033[2J\033[H'
echo "========================================================================"
echo "  LineageOS 24 PC — Lenovo Yoga Book Internal eMMC Erase & Installer"
echo "========================================================================"
echo ""

if [ ! -f "$SRC_DIR/system.img" ] || [ ! -f "$SRC_DIR/kernel" ] || [ ! -f "$SRC_DIR/initrd.img" ]; then
    echo "ERROR: Required LineageOS files missing in source directory: $SRC_DIR"
    ls -la "$SRC_DIR" 2>/dev/null || true
    exit 1
fi

echo "[1/6] Searching for Lenovo Yoga Book internal eMMC (ACPI 80860F14:00)..."
EMMC=""
for _ in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do
    for d in /sys/devices/pci0000:00/80860F14:00/mmc_host/*/mmc*/block/mmcblk*; do
        [ -e "$d" ] || continue
        case "$(basename "$d")" in
            mmcblk[0-9]) EMMC="$(basename "$d")"; break 2 ;;
        esac
    done
    sleep 1
done

if [ -z "$EMMC" ] || [ ! -b "/dev/$EMMC" ]; then
    echo ""
    echo "ERROR: Internal Yoga Book eMMC (ACPI 80860F14:00) was NOT found."
    echo "Refusing to erase any other disk. Remove the USB drive and reboot."
    exit 1
fi

if grep -q "/dev/$EMMC" /proc/mounts 2>/dev/null; then
    for m in /dev/${EMMC}p*; do
        [ -b "$m" ] && umount "$m" 2>/dev/null || true
    done
fi
if grep -q "/dev/$EMMC" /proc/mounts 2>/dev/null; then
    echo "ERROR: /dev/$EMMC is currently mounted (cannot erase safely):"
    grep "/dev/$EMMC" /proc/mounts || true
    exit 1
fi

SECTORS="$(cat "/sys/block/$EMMC/size" 2>/dev/null || echo 0)"
SIZE_GIB="$(awk "BEGIN { printf \"%.1f\", ($SECTORS * 512) / (1024*1024*1024) }")"

echo "  Found internal eMMC : /dev/$EMMC ($SIZE_GIB GiB)"
echo "  Install source      : $SRC_DIR"
echo ""
echo "  WARNING: ALL EXISTING DATA (Windows / BitLocker / old OS) on /dev/$EMMC"
echo "           WILL BE PERMANENTLY ERASED!"
echo ""
for s in 10 9 8 7 6 5 4 3 2 1; do
    printf "\r  Hold POWER button 4s to cancel. Starting erase in %2d seconds... " "$s"
    sleep 1
done
printf "\n\n"

echo "[2/6] Wiping old partition tables and creating fresh GPT on /dev/$EMMC..."
dd if=/dev/zero of="/dev/$EMMC" bs=1M count=4 conv=fsync 2>/dev/null
if [ "$SECTORS" -gt 8192 ]; then
    dd if=/dev/zero of="/dev/$EMMC" bs=512 seek="$((SECTORS - 2048))" count=2048 conv=fsync 2>/dev/null || true
fi

/sbin/sfdisk "/dev/$EMMC" << 'EOF'
label: gpt
unit: sectors

size=512M, type=C12A7328-F81F-11D2-BA4B-00A0C93EC93B, name="LINEAGE_ESP"
type=0FC63DAF-8483-4772-8E79-3D69D8477DE4, name="LINEAGE_PC"
EOF

blockdev --rereadpt "/dev/$EMMC" 2>/dev/null || true
P1="/dev/${EMMC}p1"
P2="/dev/${EMMC}p2"
for _ in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do
    [ -b "$P1" ] && [ -b "$P2" ] && break
    sleep 1
done
if [ ! -b "$P1" ] || [ ! -b "$P2" ]; then
    echo "ERROR: Partition nodes $P1 / $P2 did not appear after repartitioning."
    exit 1
fi

echo "[3/6] Formatting $P1 (FAT32 LINEAGE_ESP) and $P2 (ext4 LINEAGE_PC)..."
/sbin/mkfs.fat -F 32 -n LINEAGE_ESP "$P1"
/sbin/mke2fs -t ext4 -F -m 1 -L LINEAGE_PC "$P2"

mkdir -p /mnt/emmc_esp /mnt/emmc_pc

echo "[4/6] Installing UEFI rEFInd, GRUB fallback, and kernels to $P1..."
mount -t vfat -o rw,noatime "$P1" /mnt/emmc_esp
mkdir -p /mnt/emmc_esp/EFI/BOOT /mnt/emmc_esp/boot/grub /mnt/emmc_esp/lineage
cp -r "$EFI_SRC"/. /mnt/emmc_esp/EFI/BOOT/
cp -f "$REFIND_EMMC" /mnt/emmc_esp/EFI/BOOT/refind.conf
cp -f "$GRUB_EMMC" /mnt/emmc_esp/boot/grub/grub.cfg
cp -f "$SRC_DIR/kernel" "$SRC_DIR/initrd.img" /mnt/emmc_esp/lineage/
[ -f "$SRC_DIR/kernel-6.18" ] && cp -f "$SRC_DIR/kernel-6.18" /mnt/emmc_esp/lineage/
[ -f "$SRC_DIR/kernel-pc-stock" ] && cp -f "$SRC_DIR/kernel-pc-stock" /mnt/emmc_esp/lineage/
cp -f "$REFIND_LINUX_EMMC" /mnt/emmc_esp/lineage/refind_linux.conf
sync
umount /mnt/emmc_esp

echo "[5/6] Copying LineageOS system.img (~5.1 GiB) to $P2 (this takes 3-5 min)..."
mount -t ext4 -o rw,noatime "$P2" /mnt/emmc_pc
mkdir -p /mnt/emmc_pc/lineage/userdata /mnt/emmc_pc/lineage/metadata /mnt/emmc_pc/boot/grub
printf 'emmc\n' > /mnt/emmc_pc/lineage/install-emmc.id
chmod 0444 /mnt/emmc_pc/lineage/install-emmc.id
cp -f "$GRUB_EMMC" /mnt/emmc_pc/boot/grub/grub.cfg
cp -f "$SRC_DIR/kernel" "$SRC_DIR/initrd.img" /mnt/emmc_pc/lineage/
[ -f "$SRC_DIR/kernel-6.18" ] && cp -f "$SRC_DIR/kernel-6.18" /mnt/emmc_pc/lineage/
[ -f "$SRC_DIR/kernel-pc-stock" ] && cp -f "$SRC_DIR/kernel-pc-stock" /mnt/emmc_pc/lineage/
cp -f "$REFIND_LINUX_EMMC" /mnt/emmc_pc/lineage/refind_linux.conf
for extra in grubx64.efi shimx64.efi mmx64.efi ENROLL_THIS_KEY_IN_MOKMANAGER.der SECURE_BOOT.txt; do
    [ -f "$SRC_DIR/$extra" ] && cp -f "$SRC_DIR/$extra" /mnt/emmc_pc/lineage/
done
[ -d "$SRC_DIR/grub-pc" ] && cp -a "$SRC_DIR/grub-pc" /mnt/emmc_pc/lineage/

/init --copy-progress "$SRC_DIR/system.img" /mnt/emmc_pc/lineage/system.img
sync
umount /mnt/emmc_pc

echo "[6/6] Updating UEFI BootOrder entry..."
if [ -d /sys/firmware/efi ] && [ -f /lib/modules/efivarfs.ko ]; then
    insmod /lib/modules/efivarfs.ko 2>/dev/null || true
    mount -t efivarfs efivarfs /sys/firmware/efi/efivars 2>/dev/null || true
    if [ -x /usr/sbin/efibootmgr ]; then
        for bnum in $(/usr/sbin/efibootmgr 2>/dev/null | sed -n 's/^Boot\([0-9A-Fa-f]\{4\}\)\*\{0,1\} LineageOS Yoga Book.*/\1/p'); do
            /usr/sbin/efibootmgr -b "$bnum" -B >/dev/null 2>&1 || true
        done
        /usr/sbin/efibootmgr -c -d "/dev/$EMMC" -p 1 -L "LineageOS Yoga Book" -l '\EFI\BOOT\BOOTX64.EFI' 2>&1 || true
    fi
fi

sync
echo ""
echo "========================================================================"
echo "  SUCCESS! LineageOS 24 PC is installed on /dev/$EMMC ($SIZE_GIB GiB)."
echo "  1. Unplug the USB flash drive when the tablet powers off."
echo "  2. Press POWER to turn the Yoga Book back on (boots from eMMC)."
echo "  Powering off cleanly in 15 seconds..."
echo "========================================================================"
sleep 15
poweroff -f || reboot -f
