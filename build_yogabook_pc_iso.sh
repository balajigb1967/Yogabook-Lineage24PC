#!/usr/bin/env bash
set -euo pipefail

WS="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUNDLE="${BUNDLE:-$([ -d "$WS/bundle" ] && echo "$WS/bundle" || echo "/home/balaji/yogabook-lineage24/iso_patches_bundle")}"
FW_SRC="${FW_SRC:-$([ -d "$BUNDLE/firmware/brcm" ] && echo "$BUNDLE/firmware/brcm" || echo "/home/balaji/yogabook-lineage24/firmware/brcm")}"

WORK="$WS/work"
ISO_ROOT="$WORK/iso_root"
INITRD_DIR="$WORK/initrd_build"
MOD_TMP_618="$WORK/mods_618"
KERNEL_74="${KERNEL_74:-$([ -f "$WORK/kernel-7.4" ] && echo "$WORK/kernel-7.4" || echo "$BUNDLE/kernel/kernel-7.4")}"
MOD_74_ROOT="$WORK/mods_74_install/lib/modules"

# Prefer the newest non-empty lineage-pc-gapps-*.iso in work/ or ~/Downloads if present
DEFAULT_ISO="$HOME/Downloads/lineage-pc-gapps-20261130-2136.iso"
LATEST_ISO="$(ls -t "$WORK"/lineage-pc-gapps-*.iso "$HOME"/Downloads/lineage-pc-gapps-*.iso 2>/dev/null | while read -r f; do [ -s "$f" ] && { echo "$f"; break; }; done || true)"
BASE_ISO="${BASE_ISO:-${LATEST_ISO:-$DEFAULT_ISO}}"

OUT_ISO="$WS/out/lineage-pc-24.0-yogabook-gapps.iso"

log() { echo; echo "==> $*"; }
die() { echo "ERROR: $*" >&2; exit 1; }

[ -f "$BASE_ISO" ] || die "Base ISO missing: $BASE_ISO (pass BASE_ISO=/path/to/lineage-pc-gapps.iso)"
[ -f "$KERNEL_74" ] || die "7.4 kernel missing: $KERNEL_74"
[ -d "$MOD_74_ROOT" ] || [ -f "$BUNDLE/kernel/modules_74_flat.tar.xz" ] || die "7.4 modules missing"
[ -f "$BUNDLE/kernel/kernel-6.18.21" ] || die "6.18.21 kernel missing"
[ -f "$BUNDLE/kernel/modules-6.18.21-zenith-g23388552970f-dirty.tar.gz" ] || [ -f "$BUNDLE/kernel/modules_618_flat.tar.xz" ] || die "6.18.21 modules missing"
[ -x "$WORK/bin/tinymix" ] || die "Static tinymix missing"
[ -x "$WORK/bin/pc-init" ] || die "Static pc-init missing"

MOD_74_SRC=""
if [ -d "$MOD_74_ROOT" ]; then
    MOD_74_SRC="$(find "$MOD_74_ROOT" -mindepth 1 -maxdepth 1 -type d | head -n 1 || true)"
fi

log "[1/7] Extracting base ISO ($BASE_ISO) into $ISO_ROOT"
rm -rf "$ISO_ROOT" "$INITRD_DIR" "$MOD_TMP_618" "$WORK/system.img"
mkdir -p "$ISO_ROOT" "$INITRD_DIR" "$MOD_TMP_618" "$WS/out"
7z x "$BASE_ISO" -o"$ISO_ROOT" -y >/dev/null
[ "${REMOVE_BASE_ISO:-0}" = "1" ] && rm -f "$BASE_ISO"
rm -rf "$ISO_ROOT/[BOOT]"
chmod -R u+w "$ISO_ROOT"
ls -lh "$ISO_ROOT/lineage/"

flatten_modules() {
    local src_dir="$1"
    local dst_dir="$2"
    local blocklist_csv="$3"
    local softdep_lines="$4"
    rm -rf "$dst_dir"
    mkdir -p "$dst_dir"

    python3 - "$src_dir" "$dst_dir" "$blocklist_csv" "$softdep_lines" << 'PYEOF'
import os, shutil, sys
from pathlib import Path

src = Path(sys.argv[1])
dst = Path(sys.argv[2])
blocklist = [b.strip() for b in sys.argv[3].split(",") if b.strip()]
extra_softdep = [s for s in sys.argv[4].splitlines() if s.strip()]

KEEP_SUBTREES = (
    "arch/x86/crypto/",
    "arch/x86/kvm/",
    "crypto/",
    "drivers/ata/",
    "drivers/acpi/",
    "drivers/bluetooth/",
    "drivers/platform/x86/intel/",
    "drivers/power/",
    "drivers/tty/serial/",
    "drivers/usb/serial/",
    "drivers/net/wwan/",
    "drivers/dma/dw/",
    "drivers/extcon/",
    "drivers/gpio/",
    "drivers/gpu/drm/i915/",
    "drivers/gpu/drm/virtio/",
    "drivers/gpu/drm/vmwgfx/",
    "drivers/gpu/drm/drm",
    "drivers/gpu/drm/display/",
    "drivers/gpu/drm/ttm/",
    "drivers/hid/hid-generic",
    "drivers/hid/hid-multitouch",
    "drivers/hid/hid-sensor",
    "drivers/hid/i2c-hid/",
    "drivers/hid/intel-ish-hid/",
    "drivers/hid/usbhid/",
    "drivers/i2c/",
    "drivers/iio/accel/",
    "drivers/iio/buffer/",
    "drivers/iio/common/",
    "drivers/iio/gyro/",
    "drivers/iio/light/",
    "drivers/iio/magnetometer/",
    "drivers/iio/orientation/",
    "drivers/iio/position/",
    "drivers/iio/trigger/",
    "drivers/input/misc/uinput",
    "drivers/input/misc/drv260x",
    "drivers/input/touchscreen/goodix",
    "drivers/leds/",
    "drivers/media/i2c/ov2740",
    "drivers/media/i2c/ov8858",
    "drivers/media/i2c/wv517s",
    "drivers/media/usb/uvc/",
    "drivers/mmc/",
    "drivers/net/usb/",
    "drivers/net/wireless/broadcom/",
    "drivers/net/wireless/intel/",
    "drivers/net/wireless/realtek/",
    "drivers/net/wireless/mediatek/",
    "drivers/net/wireless/ath/",
    "drivers/net/tun",
    "drivers/net/veth",
    "drivers/net/wireguard/",
    "drivers/platform/x86/lenovo/",
    "drivers/platform/x86/x86-android-tablets/",
    "drivers/pwm/",
    "drivers/staging/media/atomisp/",
    "drivers/tty/serial/8250/8250_lpss",
    "drivers/usb/class/",
    "drivers/usb/roles/",
    "drivers/usb/storage/",
    "drivers/vhost/",
    "drivers/virtio/",
    "fs/btrfs/",
    "fs/efivarfs/",
    "fs/exfat/",
    "fs/f2fs/",
    "fs/ntfs3/",
    "fs/overlayfs/",
    "net/bluetooth/",
    "net/bridge/",
    "net/ipv4/netfilter/",
    "net/ipv6/netfilter/",
    "net/mac80211/",
    "net/netfilter/",
    "net/rfkill/",
    "net/sched/",
    "net/vmw_vsock/",
    "net/wireless/",
    "sound/soc/codecs/snd-soc-rt5677",
    "sound/soc/codecs/snd-soc-rl6231",
    "sound/soc/codecs/snd-soc-ts3a227e",
    "sound/soc/intel/",
    "sound/soc/sof/",
    "sound/usb/",
    "sound/x86/",
)

dep_map = {}
with open(src / "modules.dep", "r") as fh:
    for line in fh:
        line = line.strip()
        if not line or ":" not in line:
            continue
        mod, deps = line.split(":", 1)
        dep_map[os.path.basename(mod.strip())] = [os.path.basename(d.strip()) for d in deps.split() if d.strip()]

all_kos = {}
seed = set()
for root, _, files in os.walk(src / "kernel"):
    for f in files:
        if not f.endswith(".ko"):
            continue
        p = Path(root) / f
        all_kos[f] = p
        rel = p.relative_to(src / "kernel").as_posix()
        if rel.startswith(KEEP_SUBTREES):
            seed.add(f)

kept = set(seed)
stack = list(seed)
while stack:
    m = stack.pop()
    for d in dep_map.get(m, []):
        if d not in kept and d in all_kos:
            kept.add(d)
            stack.append(d)

for f in kept:
    shutil.copy2(all_kos[f], dst / f)

kept_modnames = {f[:-3].replace("-", "_") for f in kept}

dep_lines = []
for mod_base in sorted(kept):
    deps = [f"/vendor/lib/modules/{d}" for d in dep_map.get(mod_base, []) if d in kept]
    dep_lines.append(f"/vendor/lib/modules/{mod_base}: {' '.join(deps)}".rstrip())
(dst / "modules.dep").write_text("\n".join(dep_lines) + "\n")

import fnmatch

kept_aliases = []
alias_p = src / "modules.alias"
if alias_p.exists():
    alias_lines = []
    for line in alias_p.read_text().splitlines():
        if line.startswith("alias "):
            parts = line.rsplit(" ", 1)
            if len(parts) == 2 and parts[1].replace("-", "_") in kept_modnames:
                alias_lines.append(line)
                kept_aliases.append(parts[0].split(None, 1)[1])
        else:
            alias_lines.append(line)
    (dst / "modules.alias").write_text("\n".join(alias_lines) + "\n")

def target_exists(tok: str) -> bool:
    ntok = tok.replace("-", "_")
    if ntok in kept_modnames:
        return True
    return any(fnmatch.fnmatch(tok, pat) or fnmatch.fnmatch(ntok, pat) for pat in kept_aliases)

softdep_lines = []
for raw_text in [
    (src / "modules.softdep").read_text() if (src / "modules.softdep").exists() else "",
    "\n".join(extra_softdep),
]:
    for line in raw_text.splitlines():
        s = line.strip()
        if not s or s.startswith("#"):
            softdep_lines.append(line)
            continue
        parts = s.split()
        # Android libmodprobe aborts (SIGABRT via unordered_map::at or <4 entries check)
        # if a softdep line has <4 tokens or references a parent module/target missing from modules.dep.
        if len(parts) < 4 or parts[0] != "softdep":
            continue
        parent = parts[1].replace("-", "_")
        if parent not in kept_modnames:
            continue
        out_clauses = []
        cur_kind = None
        cur_tgts = []
        for tok in parts[2:]:
            if tok in ("pre:", "post:"):
                if cur_kind and cur_tgts:
                    out_clauses.extend([cur_kind, *cur_tgts])
                cur_kind = tok
                cur_tgts = []
            elif cur_kind and target_exists(tok):
                cur_tgts.append(tok)
        if cur_kind and cur_tgts:
            out_clauses.extend([cur_kind, *cur_tgts])
        if out_clauses:
            softdep_lines.append(f"softdep {parts[1]} {' '.join(out_clauses)}")

(dst / "modules.softdep").write_text("\n".join(softdep_lines) + "\n")

if (src / "modules.order").exists():
    order_lines = []
    for line in (src / "modules.order").read_text().splitlines():
        b = os.path.basename(line.strip())
        if b in kept:
            order_lines.append(b)
    (dst / "modules.order").write_text("\n".join(order_lines) + "\n")
(dst / "modules.builtin").write_text("")
(dst / "modules.devname").write_text("")

(dst / "modules.blocklist").write_text("".join(f"blocklist {b}\n" for b in blocklist))

# Load brcmfmac vendor sub-modules before brcmfmac so fwvid_attach never hits request_module race
load_mods = [
    "dw_dmac_core.ko",
    "8250_lpss.ko",
    "pwm-lpss.ko",
    "pwm-lpss-pci.ko",
    "pwm-lpss-platform.ko",
    "lenovo-yogabook.ko",
    "industrialio.ko",
    "kfifo_buf.ko",
    "industrialio-triggered-buffer.ko",
    "hid-sensor-trigger.ko",
    "hid-sensor-iio-common.ko",
    "intel-ishtp.ko",
    "intel-ish-ipc.ko",
    "intel-ishtp-hid.ko",
    "hid-sensor-hub.ko",
    "hid-sensor-accel-3d.ko",
    "hid-sensor-rotation.ko",
    "hid-sensor-als.ko",
    "hid-sensor-custom-intel-hinge.ko",
    "cfg80211.ko",
    "brcmutil.ko",
    "brcmfmac-wcc.ko",
    "brcmfmac-cyw.ko",
    "brcmfmac-bca.ko",
    "brcmfmac.ko",
    "btbcm.ko",
    "hci_uart.ko",
    "r8152.ko",
    "uinput.ko",
    "vhost_net.ko",
    "snd-intel-dspcfg.ko",
    "snd-intel-sst-core.ko",
    "snd-intel-sst-acpi.ko",
    "snd-soc-sst-atom-hifi2-platform.ko",
    "snd-soc-rl6231.ko",
    "snd-soc-rt5677-spi.ko",
    "snd-soc-rt5677.ko",
    "snd-soc-ts3a227e.ko",
    "snd-soc-sst-cht-rt5677.ko",
    "extcon-intel-cht-wc.ko",
    "bq25890_charger.ko",
    "ac.ko",
    "cdc_mbim.ko",
    "cdc_acm.ko",
    "wwan.ko",
    "wv517s.ko",
    "ov2740.ko",
    "ov8858.ko",
    "atomisp_gmin_platform.ko",
    "atomisp.ko",
]
existing = [m for m in load_mods if (dst / m).exists()]
(dst / "modules.load").write_text("\n".join(existing) + "\n")
print(f"{dst.name}: {len(kept)}/{len(all_kos)} flattened .ko modules, {len(existing)} modules.load entries.")
PYEOF
}

log "[2/7] Preparing flattened 7.4 and 6.18.21 module trees"
if [ -n "$MOD_74_SRC" ] && [ -f "$MOD_74_SRC/modules.dep" ]; then
    flatten_modules "$MOD_74_SRC" "$WORK/modules_74_flat" "snd_hdmi_lpe_audio,rfkill_gpio,rfkill-gpio" ""
else
    rm -rf "$WORK/modules_74_flat"
    tar -xJf "$BUNDLE/kernel/modules_74_flat.tar.xz" -C "$WORK"
    echo "modules_74_flat: extracted pre-flattened archive ($(find "$WORK/modules_74_flat" -name '*.ko' | wc -l) .ko modules)"
fi
if [ -f "$BUNDLE/kernel/modules-6.18.21-zenith-g23388552970f-dirty.tar.gz" ]; then
    tar -xzf "$BUNDLE/kernel/modules-6.18.21-zenith-g23388552970f-dirty.tar.gz" -C "$MOD_TMP_618"
    flatten_modules "$MOD_TMP_618/6.18.21-zenith-g23388552970f-dirty" "$WORK/modules_618_flat" \
        "snd_hdmi_lpe_audio,rfkill_gpio,rfkill-gpio" ""
else
    rm -rf "$WORK/modules_618_flat"
    tar -xJf "$BUNDLE/kernel/modules_618_flat.tar.xz" -C "$WORK"
    echo "modules_618_flat: extracted pre-flattened archive ($(find "$WORK/modules_618_flat" -name '*.ko' | wc -l) .ko modules)"
fi

install_brcm_fw() {
    local brcm_dir="$1"
    local cyp_dir="$2"
    local intel_dir="$3"
    local fw_src="$4"
    local bt_hcd="$5"
    local sst_bin="$6"

    mkdir -p "$brcm_dir" "$cyp_dir" "$intel_dir"
    cp -f "$fw_src/brcmfmac4356-pcie.bin" "$brcm_dir/brcmfmac4356-pcie.bin"
    cp -f "$fw_src/brcmfmac4356-pcie.clm_blob" "$brcm_dir/brcmfmac4356-pcie.clm_blob"
    cp -f "$fw_src/brcmfmac4356-pcie.bin" "$cyp_dir/cyfmac4356-pcie.bin"
    cp -f "$fw_src/brcmfmac4356-pcie.clm_blob" "$cyp_dir/cyfmac4356-pcie.clm_blob"

    for board in \
        "LENOVO-Lenovo YB1-X91L" \
        "LENOVO-Lenovo YB1-X90F" \
        "LENOVO-Lenovo YB1-X91F" \
        "LENOVO-LenovoYB1_X91L" \
        "LENOVO-Lenovo_YB1_X91L" \
        "LENOVO-LenovoYB1_X90F" \
        "LENOVO-Lenovo_YB1_X90F" \
        "LENOVO-LenovoYB1_X91F" \
        "LENOVO-Lenovo_YB1_X91F" \
        "LenovoYB1_X91L" \
        "Lenovo_YB1_X91L" \
        "Intel_Corporation-CHERRYVIEW_D1_PLATFORM"; do
        cp -f "$fw_src/brcmfmac4356-pcie.LENOVO-LenovoYB1_X91L.txt" "$brcm_dir/brcmfmac4356-pcie.${board}.txt"
    done
    cp -f "$fw_src/brcmfmac4356-pcie.LENOVO-LenovoYB1_X91L.txt" "$brcm_dir/brcmfmac4356-pcie.txt"

    # Symlink board-specific .bin / .clm_blob names (including DMI space names) to main firmware
    for board in "LENOVO-Lenovo YB1-X91L" "LENOVO-Lenovo YB1-X90F" "LENOVO-Lenovo YB1-X91F"; do
        ln -sf brcmfmac4356-pcie.bin "$brcm_dir/brcmfmac4356-pcie.${board}.bin"
        ln -sf brcmfmac4356-pcie.clm_blob "$brcm_dir/brcmfmac4356-pcie.${board}.clm_blob"
    done

    cp -f "$bt_hcd" "$brcm_dir/BCM4356A2.hcd"
    cp -f "$sst_bin" "$intel_dir/fw_sst_22a8.bin"
}

log "[3/7] Repacking lineage/initrd.img with multi-kernel pc-init + early firmware + eMMC installer"
cd "$INITRD_DIR"
gzip -dc "$ISO_ROOT/lineage/initrd.img" | cpio -idm >/dev/null 2>&1
cp -f "$WORK/bin/pc-init" ./init
chmod 0755 ./init

install_brcm_fw \
    "lib/firmware/brcm" \
    "lib/firmware/cypress" \
    "lib/firmware/intel" \
    "$FW_SRC" \
    "$BUNDLE/bluetooth/BCM4356A2.hcd" \
    "$BUNDLE/audio/firmware/intel/fw_sst_22a8.bin"
chmod -R a+rX lib/firmware

mkdir -p ./bin ./sbin ./usr/sbin ./lib/modules ./usr/lib ./etc ./emmc_install/efi_boot/drivers_x64 ./emmc_install/efi_boot/icons

docker run --rm -v "$INITRD_DIR:/out" alpine sh -c '
    set -eu
    apk add --no-cache busybox-static sfdisk dosfstools e2fsprogs efibootmgr >/dev/null 2>&1
    mkdir -p /out/bin /out/lib /out/usr/lib /out/sbin /out/usr/sbin /out/etc
    cp -f /bin/busybox.static /out/bin/busybox
    chmod 0755 /out/bin/busybox
    cp -L /lib/ld-musl-x86_64.so.1 /out/lib/ld-musl-x86_64.so.1
    ln -sf ld-musl-x86_64.so.1 /out/lib/libc.musl-x86_64.so.1
    cp -f /etc/mke2fs.conf /out/etc/mke2fs.conf
    for b in /sbin/sfdisk /sbin/mkfs.fat /sbin/mke2fs /usr/sbin/efibootmgr; do
        cp -L "$b" "/out$b"
        ldd "$b" | awk "/=> \//{print \$3}" | while read -r lib; do
            [ -n "$lib" ] && [ -e "$lib" ] && cp -L "$lib" "/out/usr/lib/$(basename "$lib")"
        done
    done
    chmod 0755 /out/lib/ld-musl-x86_64.so.1 /out/sbin/* /out/usr/sbin/*
'

for cmd in [ [[ awk basename blockdev cat chmod clear cp dd echo grep insmod ln ls mkdir mknod mount mv poweroff printf reboot rm sed sh sleep stat sync tr truncate umount usleep; do
    ln -sf busybox "./bin/$cmd"
done

cp -f "$WORK/modules_74_flat/efivarfs.ko" ./lib/modules/efivarfs.ko
chmod 0644 ./lib/modules/efivarfs.ko
cp -f "$WS/refind/BOOTX64.EFI" ./emmc_install/efi_boot/BOOTX64.EFI
cp -f "$WS/refind/BOOTIA32.EFI" ./emmc_install/efi_boot/BOOTIA32.EFI
cp -f "$ISO_ROOT/EFI/BOOT/grubx64.efi" ./emmc_install/efi_boot/grubx64.efi
[ -f "$ISO_ROOT/EFI/BOOT/mmx64.efi" ] && cp -f "$ISO_ROOT/EFI/BOOT/mmx64.efi" ./emmc_install/efi_boot/mmx64.efi
cp -f "$WS/refind/drivers_x64/"*.efi ./emmc_install/efi_boot/drivers_x64/
cp -a "$WS/refind/icons/." ./emmc_install/efi_boot/icons/
cp -f "$WS/overlays/boot/refind-emmc.conf" ./emmc_install/refind-emmc.conf
cp -f "$WS/overlays/boot/grub-emmc.cfg" ./emmc_install/grub-emmc.cfg
cp -f "$WS/overlays/boot/refind_linux-emmc.conf" ./emmc_install/refind_linux-emmc.conf
cp -f "$WS/overlays/initrd/erase_and_install.sh" ./emmc_install/erase_and_install.sh
chmod 0755 ./emmc_install/erase_and_install.sh

find . | cpio -o -H newc 2>/dev/null | gzip -9 > "$ISO_ROOT/lineage/initrd.img"
ls -lh "$ISO_ROOT/lineage/initrd.img"

log "[4/7] Expanding and patching lineage/system.img (7.4 + 6.18 + 7.2 modules, drivers, HALs, auto-ADB)"
SYS_IMG="$WORK/system.img"
mv "$ISO_ROOT/lineage/system.img" "$SYS_IMG"

MOD_74_MB=$(du -sm "$WORK/modules_74_flat" | awk '{print $1}')
MOD_618_MB=$(du -sm "$WORK/modules_618_flat" | awk '{print $1}')
GROW_MB=$((MOD_74_MB + MOD_618_MB + 384))

SYS_IS_EROFS=0
rm -f "$WORK/system.erofs.img"
if python3 -c "import sys; f=open(sys.argv[1],'rb'); f.seek(1024); sys.exit(0 if f.read(4)==b'\xe2\xe1\xf5\xe0' else 1)" "$SYS_IMG"; then
    SYS_IS_EROFS=1
    EXT4_SIZE_MB=$((MOD_74_MB + MOD_618_MB + 6400))
    echo "Detected EROFS base system.img; converting to ${EXT4_SIZE_MB}M ext4 (7.4 modules: ${MOD_74_MB}M, 6.18 modules: ${MOD_618_MB}M)"
    mv "$SYS_IMG" "$WORK/system.erofs.img"
    truncate -s "${EXT4_SIZE_MB}M" "$SYS_IMG"
else
    echo "Growing system.img by ${GROW_MB}M (7.4 modules: ${MOD_74_MB}M, 6.18 modules: ${MOD_618_MB}M)"
    truncate -s +"${GROW_MB}M" "$SYS_IMG"
    e2fsck -pf "$SYS_IMG" >/dev/null 2>&1 || true
    resize2fs "$SYS_IMG" >/dev/null
fi

ADB_PUB="$WORK/adb_keys"
ADB_KEY_SRC="${ADB_PUBKEY_FILE:-$HOME/.android/adbkey.pub}"
if [ -f "$ADB_KEY_SRC" ]; then
    cp -f "$ADB_KEY_SRC" "$ADB_PUB"
else
    : > "$ADB_PUB"
fi

docker run --rm --privileged -v /dev:/dev \
    -v "$WORK:/work" \
    -v "$WS/overlays:/overlays:ro" \
    -v "$BUNDLE:/bundle:ro" \
    -v "$FW_SRC:/fwsrc:ro" \
    alpine sh -c '
    set -eu
    apk add --no-cache e2fsprogs attr xz patchelf erofs-utils >/dev/null 2>&1
    mkdir -p /mnt/sys
    trap "sync; umount /mnt/sys 2>/dev/null || true" EXIT
    if [ -f /work/system.erofs.img ]; then
        mke2fs -t ext4 -F -q -m 0 -b 4096 -i 16384 -I 256 /work/system.img
        mount -t ext4 -o loop,rw /work/system.img /mnt/sys
        echo "Extracting EROFS system.img into ext4 (preserving SELinux xattrs)..."
        fsck.erofs --extract=/mnt/sys --force --overwrite --preserve --xattrs /work/system.erofs.img
        rm -f /work/system.erofs.img
    else
        mount -t ext4 -o loop,rw /work/system.img /mnt/sys
    fi

    S=/mnt/sys/system
    V=$S/vendor

    # 1. Preserve stock 7.2.15 modules as modules-7.2, install 7.4 as default modules, 6.18.21 as modules-6.18
    echo "Installing multi-kernel module trees (7.4 default, 6.18, stock 7.2)..."
    rm -rf "$V/lib/modules-7.2" "$V/lib/modules-6.18"
    if [ -d "$V/lib/modules" ]; then
        mv "$V/lib/modules" "$V/lib/modules-7.2"
    fi
    mkdir -p "$V/lib/modules" "$V/lib/modules-6.18"
    cp -a /work/modules_74_flat/. "$V/lib/modules/"
    cp -a /work/modules_618_flat/. "$V/lib/modules-6.18/"
    for mdir in "$V/lib/modules" "$V/lib/modules-6.18" "$V/lib/modules-7.2"; do
        [ -d "$mdir" ] || continue
        chown -R 0:0 "$mdir"
        chmod 0755 "$mdir"
        chmod 0644 "$mdir"/*
        find "$mdir" -exec setfattr -h -n security.selinux -v "u:object_r:vendor_file:s0" {} +
    done

    # 2. Install Yoga Book Wi-Fi, Bluetooth & SST Audio firmware (including space-named DMI NVRAM/symlinks)
    echo "Installing Yoga Book firmware..."
    mkdir -p "$V/firmware/brcm" "$V/firmware/cypress" "$V/firmware/intel"
    cp -f /fwsrc/brcmfmac4356-pcie.bin "$V/firmware/brcm/brcmfmac4356-pcie.bin"
    cp -f /fwsrc/brcmfmac4356-pcie.clm_blob "$V/firmware/brcm/brcmfmac4356-pcie.clm_blob"
    cp -f /fwsrc/brcmfmac4356-pcie.bin "$V/firmware/cypress/cyfmac4356-pcie.bin"
    cp -f /fwsrc/brcmfmac4356-pcie.clm_blob "$V/firmware/cypress/cyfmac4356-pcie.clm_blob"
    for board in \
        "LENOVO-Lenovo YB1-X91L" \
        "LENOVO-Lenovo YB1-X90F" \
        "LENOVO-Lenovo YB1-X91F" \
        "LENOVO-LenovoYB1_X91L" \
        "LENOVO-Lenovo_YB1_X91L" \
        "LENOVO-LenovoYB1_X90F" \
        "LENOVO-Lenovo_YB1_X90F" \
        "LENOVO-LenovoYB1_X91F" \
        "LENOVO-Lenovo_YB1_X91F" \
        "LenovoYB1_X91L" \
        "Lenovo_YB1_X91L" \
        "Intel_Corporation-CHERRYVIEW_D1_PLATFORM"; do
        cp -f /fwsrc/brcmfmac4356-pcie.LENOVO-LenovoYB1_X91L.txt "$V/firmware/brcm/brcmfmac4356-pcie.${board}.txt"
    done
    cp -f /fwsrc/brcmfmac4356-pcie.LENOVO-LenovoYB1_X91L.txt "$V/firmware/brcm/brcmfmac4356-pcie.txt"
    for board in "LENOVO-Lenovo YB1-X91L" "LENOVO-Lenovo YB1-X90F" "LENOVO-Lenovo YB1-X91F"; do
        ln -sf brcmfmac4356-pcie.bin "$V/firmware/brcm/brcmfmac4356-pcie.${board}.bin"
        ln -sf brcmfmac4356-pcie.clm_blob "$V/firmware/brcm/brcmfmac4356-pcie.${board}.clm_blob"
    done
    cp -f /bundle/bluetooth/BCM4356A2.hcd "$V/firmware/brcm/BCM4356A2.hcd"
    cp -f /bundle/bluetooth/android.hardware.bluetooth-service.default "$V/bin/hw/android.hardware.bluetooth-service.default"
    chown 0:2000 "$V/bin/hw/android.hardware.bluetooth-service.default"
    chmod 0755 "$V/bin/hw/android.hardware.bluetooth-service.default"
    setfattr -n security.selinux -v "u:object_r:hal_bluetooth_default_exec:s0" "$V/bin/hw/android.hardware.bluetooth-service.default"
    if [ -f "$V/firmware/intel/ipu/shisp_2401a0_v21.bin.xz" ] && [ ! -f "$V/firmware/intel/ipu/shisp_2401a0_v21.bin" ]; then
        xz -dc "$V/firmware/intel/ipu/shisp_2401a0_v21.bin.xz" > "$V/firmware/intel/ipu/shisp_2401a0_v21.bin"
        chown 0:0 "$V/firmware/intel/ipu/shisp_2401a0_v21.bin"
        chmod 0644 "$V/firmware/intel/ipu/shisp_2401a0_v21.bin"
    fi
    # Install AtomISP YU12->MJPG camera HAL shim & hook ExternalCameraProvider
    cp -f /overlays/system/vendor/lib64/libcamera_atomisp_shim.so "$V/lib64/libcamera_atomisp_shim.so"
    chown 0:0 "$V/lib64/libcamera_atomisp_shim.so"
    chmod 0644 "$V/lib64/libcamera_atomisp_shim.so"
    setfattr -n security.selinux -v "u:object_r:vendor_file:s0" "$V/lib64/libcamera_atomisp_shim.so"
    mkdir -p "$V/app/ApertureAuxOverlay"
    cp -f /overlays/system/vendor/app/ApertureAuxOverlay/ApertureAuxOverlay.apk "$V/app/ApertureAuxOverlay/ApertureAuxOverlay.apk"
    chown 0:0 "$V/app/ApertureAuxOverlay" "$V/app/ApertureAuxOverlay/ApertureAuxOverlay.apk"
    chmod 0755 "$V/app/ApertureAuxOverlay"
    chmod 0644 "$V/app/ApertureAuxOverlay/ApertureAuxOverlay.apk"
    setfattr -n security.selinux -v "u:object_r:vendor_app_file:s0" "$V/app/ApertureAuxOverlay" "$V/app/ApertureAuxOverlay/ApertureAuxOverlay.apk"
    if ! patchelf --print-needed "$V/bin/hw/android.hardware.camera.provider-V1-external-service" | grep -q "libcamera_atomisp_shim.so"; then
        patchelf --add-needed libcamera_atomisp_shim.so "$V/bin/hw/android.hardware.camera.provider-V1-external-service"
        chown 0:2000 "$V/bin/hw/android.hardware.camera.provider-V1-external-service"
        chmod 0755 "$V/bin/hw/android.hardware.camera.provider-V1-external-service"
        setfattr -n security.selinux -v "u:object_r:hal_camera_default_exec:s0" "$V/bin/hw/android.hardware.camera.provider-V1-external-service"
    fi
    cp -f /bundle/audio/firmware/intel/fw_sst_22a8.bin "$V/firmware/intel/fw_sst_22a8.bin"
    chown -R 0:0 "$V/firmware/brcm" "$V/firmware/cypress" "$V/firmware/intel"
    chmod 0644 "$V/firmware/brcm"/brcmfmac4356*.txt "$V/firmware/brcm/brcmfmac4356-pcie.bin" "$V/firmware/brcm/brcmfmac4356-pcie.clm_blob" "$V/firmware/brcm/BCM4356A2.hcd" "$V/firmware/cypress"/cyfmac4356* "$V/firmware/intel/fw_sst_22a8.bin"
    find "$V/firmware" -exec setfattr -h -n security.selinux -v "u:object_r:vendor_firmware_file:s0" {} +

    # 3. Install Halo Keyboard handler, configs & IDC
    echo "Installing Halo Keyboard daemon and configs..."
    cp -f /bundle/halo_keyboard/halo-keyboard-handler "$V/bin/halo-keyboard-handler"
    cp -f /overlays/system/vendor/bin/halo-keyboard-start.sh "$V/bin/halo-keyboard-start.sh"
    chown 0:2000 "$V/bin/halo-keyboard-handler" "$V/bin/halo-keyboard-start.sh"
    chmod 0755 "$V/bin/halo-keyboard-handler" "$V/bin/halo-keyboard-start.sh"
    setfattr -n security.selinux -v "u:object_r:vendor_file:s0" "$V/bin/halo-keyboard-handler"
    setfattr -n security.selinux -v "u:object_r:vendor_file:s0" "$V/bin/halo-keyboard-start.sh"

    mkdir -p "$V/etc/halo-keyboard" "$V/usr/idc"
    cp -a /bundle/halo_keyboard/config/. "$V/etc/halo-keyboard/"
    cp -a /bundle/halo_keyboard/idc/. "$V/usr/idc/"
    cp -a /overlays/system/vendor/usr/idc/. "$V/usr/idc/"
    chown -R 0:2000 "$V/etc/halo-keyboard" "$V/usr/idc"
    find "$V/etc/halo-keyboard" "$V/usr/idc" -type d -exec chmod 0755 {} +
    find "$V/etc/halo-keyboard" "$V/usr/idc" -type f -exec chmod 0644 {} +
    find "$V/etc/halo-keyboard" "$V/usr/idc" -exec setfattr -h -n security.selinux -v "u:object_r:vendor_configs_file:s0" {} +

    # 4. Install Audio tools & patched pc-drivers/pc-audio/yogabook-fixes
    echo "Installing Audio tools, drivers scripts, and UCM2..."
    cp -f /work/bin/tinymix "$V/bin/tinymix"
    ln -sf toybox_vendor "$V/bin/i2ctransfer"
    cp -f /overlays/system/vendor/bin/yogabook_audio_init.sh "$V/bin/yogabook_audio_init.sh"
    cp -f /overlays/system/vendor/bin/pc-audio.sh "$V/bin/pc-audio.sh"
    cp -f /overlays/system/vendor/bin/pc-drivers.sh "$V/bin/pc-drivers.sh"
    cp -f /overlays/system/vendor/bin/yogabook-fixes.sh "$V/bin/yogabook-fixes.sh"
    cp -f /overlays/system/vendor/bin/yogabook-erase-emmc.sh "$V/bin/yogabook-erase-emmc.sh"
    for f in tinymix yogabook_audio_init.sh pc-audio.sh pc-drivers.sh yogabook-fixes.sh yogabook-erase-emmc.sh; do
        chown 0:2000 "$V/bin/$f"
        chmod 0755 "$V/bin/$f"
        setfattr -n security.selinux -v "u:object_r:vendor_file:s0" "$V/bin/$f"
    done
    cp -f /overlays/system/vendor/etc/fstab.pc "$V/etc/fstab.pc"
    chown 0:0 "$V/etc/fstab.pc"
    chmod 0644 "$V/etc/fstab.pc"
    setfattr -n security.selinux -v "u:object_r:vendor_configs_file:s0" "$V/etc/fstab.pc"
    setfattr -h -n security.selinux -v "u:object_r:vendor_file:s0" "$V/bin/i2ctransfer"

    cp -f /bundle/audio/mixer_paths.xml "$V/etc/mixer_paths.xml"
    chmod 0644 "$V/etc/mixer_paths.xml"
    setfattr -n security.selinux -v "u:object_r:vendor_configs_file:s0" "$V/etc/mixer_paths.xml"

    mkdir -p "$S/usr/share/alsa/ucm2"
    cp -a /bundle/audio/ucm2/. "$S/usr/share/alsa/ucm2/"
    chown -R 0:0 "$S/usr/share/alsa/ucm2"
    find "$S/usr/share/alsa/ucm2" -type d -exec chmod 0755 {} +
    find "$S/usr/share/alsa/ucm2" -type f -exec chmod 0644 {} +
    find "$S/usr/share/alsa/ucm2" -exec setfattr -h -n security.selinux -v "u:object_r:system_file:s0" {} +

    # 5. Install Sensors udev rules & hwdb
    mkdir -p "$V/etc/udev/rules.d" "$S/etc/udev/rules.d"
    cp -f /bundle/sensors/61-yogabook-sensors.rules /bundle/sensors/61-yogabook-sensors.hwdb "$V/etc/udev/rules.d/"
    cp -f /bundle/sensors/61-yogabook-sensors.rules /bundle/sensors/61-yogabook-sensors.hwdb "$S/etc/udev/rules.d/"
    chmod 0644 "$V/etc/udev/rules.d"/* "$S/etc/udev/rules.d"/*
    find "$V/etc/udev" -exec setfattr -h -n security.selinux -v "u:object_r:vendor_configs_file:s0" {} +
    find "$S/etc/udev" -exec setfattr -h -n security.selinux -v "u:object_r:system_file:s0" {} +

    if [ -f "$V/etc/ueventd.rc" ] && ! grep -q "^/dev/cdc-wdm" "$V/etc/ueventd.rc"; then
        printf "\n# Intel XMM7260 MBIM control device\n/dev/cdc-wdm*              0660   radio      radio\n" >> "$V/etc/ueventd.rc"
        setfattr -n security.selinux -v "u:object_r:vendor_configs_file:s0" "$V/etc/ueventd.rc"
    fi
    if [ -f "$V/etc/ueventd.rc" ] && ! grep -q "^/dev/v4l-subdev" "$V/etc/ueventd.rc"; then
        printf "\n# AtomISP V4L2 sensor subdevs for camera HAL AE/AWB control\n/dev/v4l-subdev*           0660   system     camera\n" >> "$V/etc/ueventd.rc"
        setfattr -n security.selinux -v "u:object_r:vendor_configs_file:s0" "$V/etc/ueventd.rc"
    fi

    # 6. Install init.yogabook.rc, pre-authorized adb_keys, and default 220 DPI for eMMC installs
    cp -f /work/adb_keys "$V/etc/adb_keys"
    chmod 0644 "$V/etc/adb_keys"
    chown 0:0 "$V/etc/adb_keys"
    setfattr -n security.selinux -v "u:object_r:vendor_configs_file:s0" "$V/etc/adb_keys"

    cp -f /overlays/system/vendor/etc/init/init.yogabook.rc "$V/etc/init/init.yogabook.rc"
    chmod 0644 "$V/etc/init/init.yogabook.rc"
    chown 0:0 "$V/etc/init/init.yogabook.rc"
    setfattr -n security.selinux -v "u:object_r:vendor_configs_file:s0" "$V/etc/init/init.yogabook.rc"

    # Install Lineage 24 telephony feature XML + XMM7260 AIDL IRadio HAL service
    mkdir -p "$V/bin/hw" "$V/etc/vintf/manifest" "$V/etc/permissions"
    cp -f /overlays/system/vendor/bin/hw/android.hardware.radio-service.xmm7260 "$V/bin/hw/android.hardware.radio-service.xmm7260"
    chown 0:2000 "$V/bin/hw/android.hardware.radio-service.xmm7260"
    chmod 0755 "$V/bin/hw/android.hardware.radio-service.xmm7260"
    setfattr -n security.selinux -v "u:object_r:vendor_file:s0" "$V/bin/hw/android.hardware.radio-service.xmm7260"
    cp -f /overlays/system/vendor/etc/init/android.hardware.radio.xmm7260.rc "$V/etc/init/android.hardware.radio.xmm7260.rc"
    chmod 0644 "$V/etc/init/android.hardware.radio.xmm7260.rc"
    chown 0:0 "$V/etc/init/android.hardware.radio.xmm7260.rc"
    setfattr -n security.selinux -v "u:object_r:vendor_configs_file:s0" "$V/etc/init/android.hardware.radio.xmm7260.rc"
    cp -f /overlays/system/vendor/etc/vintf/manifest/android.hardware.radio.xmm7260.xml "$V/etc/vintf/manifest/android.hardware.radio.xmm7260.xml"
    chmod 0644 "$V/etc/vintf/manifest/android.hardware.radio.xmm7260.xml"
    chown 0:0 "$V/etc/vintf/manifest/android.hardware.radio.xmm7260.xml"
    setfattr -n security.selinux -v "u:object_r:vendor_configs_file:s0" "$V/etc/vintf/manifest/android.hardware.radio.xmm7260.xml"
    cp -f /overlays/system/vendor/etc/permissions/android.hardware.telephony.data.xml "$V/etc/permissions/android.hardware.telephony.data.xml"
    chmod 0644 "$V/etc/permissions/android.hardware.telephony.data.xml"
    chown 0:0 "$V/etc/permissions/android.hardware.telephony.data.xml"
    setfattr -n security.selinux -v "u:object_r:vendor_configs_file:s0" "$V/etc/permissions/android.hardware.telephony.data.xml"

    mkdir -p "$S/product/overlay" "$S/product/etc"
    for apk in PcTelephonyFrameworkOverlay.apk PcTelephonySettingsOverlay.apk; do
        cp -f "/overlays/system/product/overlay/$apk" "$S/product/overlay/$apk"
        chown 0:0 "$S/product/overlay/$apk"
        chmod 0644 "$S/product/overlay/$apk"
        setfattr -n security.selinux -v "u:object_r:system_file:s0" "$S/product/overlay/$apk"
    done
    cp -f /overlays/system/product/etc/apns-conf.xml "$S/product/etc/apns-conf.xml"
    chown 0:0 "$S/product/etc/apns-conf.xml"
    chmod 0644 "$S/product/etc/apns-conf.xml"
    setfattr -n security.selinux -v "u:object_r:system_file:s0" "$S/product/etc/apns-conf.xml"

    sed -i "s/\${ro\.boot\.lcd_density:-160}/\${ro.boot.lcd_density:-220}/g" "$V/etc/init/hw/init.pc.rc"

    # 7. Enable auto-ADB without RSA prompt & Yoga Book display/sensor/telephony props
    sed -i "s/^ro\.adb\.secure=.*/ro.adb.secure=0/" "$S/system_ext/etc/build.prop"
    if ! grep -q "^ro.adb.secure=" "$S/system_ext/etc/build.prop"; then
        echo "ro.adb.secure=0" >> "$S/system_ext/etc/build.prop"
    fi

    grep -vE "^(ro\.surface_flinger\.primary_display_orientation|vendor\.sensors\.composite\.device_orientation\.rotation_offset|ro\.vendor\.sensors\.iio\.accel\.|persist\.vendor\.pc\.sensors\.accel_mount_matrix|ro\.telephony\.|telephony\.active_modems\.|ro\.com\.android\.mobiledata|net\.tethering\.noprovisioning)" "$V/build.prop" > "$V/build.prop.tmp"
    cat << "EOFPROPS" >> "$V/build.prop.tmp"
ro.surface_flinger.primary_display_orientation=ORIENTATION_90
vendor.sensors.composite.device_orientation.rotation_offset=90
ro.vendor.sensors.iio.accel.order=1,0,2
ro.vendor.sensors.iio.accel.scale=0.00980665
persist.vendor.pc.sensors.accel_mount_matrix=0,-1,0;1,0,0;0,0,1
ro.telephony.sim_slots.count=1
telephony.active_modems.max_count=1
ro.telephony.default_network=9
ro.com.android.mobiledata=true
net.tethering.noprovisioning=true
EOFPROPS
    mv "$V/build.prop.tmp" "$V/build.prop"
    chmod 0600 "$V/build.prop"
    setfattr -n security.selinux -v "u:object_r:vendor_file:s0" "$V/build.prop"

    df -h /mnt/sys
    sync
    umount /mnt/sys
'
e2fsck -fy "$SYS_IMG" >/dev/null 2>&1 || e2fsck -fy "$SYS_IMG"
if [ "$SYS_IS_EROFS" = "1" ]; then
    resize2fs -M "$SYS_IMG" >/dev/null
    truncate -s +384M "$SYS_IMG"
    e2fsck -pf "$SYS_IMG" >/dev/null 2>&1 || true
    resize2fs "$SYS_IMG" >/dev/null
    e2fsck -fy "$SYS_IMG" >/dev/null 2>&1 || e2fsck -fy "$SYS_IMG"
fi
mv "$SYS_IMG" "$ISO_ROOT/lineage/system.img"

log "[5/7] Updating kernels (7.4 default + 6.18.21 + stock 7.2.15) and GRUB/rEFInd configs"
cp -f "$ISO_ROOT/lineage/kernel" "$ISO_ROOT/lineage/kernel-pc-stock"
cp -f "$BUNDLE/kernel/kernel-6.18.21" "$ISO_ROOT/lineage/kernel-6.18"
cp -f "$KERNEL_74" "$ISO_ROOT/lineage/kernel"
chmod 0644 "$ISO_ROOT/lineage/kernel" "$ISO_ROOT/lineage/kernel-6.18" "$ISO_ROOT/lineage/kernel-pc-stock"

cp -f "$WS/overlays/boot/grub.cfg" "$ISO_ROOT/boot/grub/grub.cfg"
cp -f "$WS/overlays/boot/loopback.cfg" "$ISO_ROOT/boot/grub/loopback.cfg"
cp -f "$WS/overlays/boot/refind_linux.conf" "$ISO_ROOT/lineage/refind_linux.conf"

# Preserve original signed GRUB as grubx64.efi fallback, install Touchscreen rEFInd as BOOTX64.EFI
cp -f "$ISO_ROOT/EFI/BOOT/grubx64.efi" "$WORK/orig_grubx64.efi"
cp -f "$ISO_ROOT/EFI/BOOT/mmx64.efi" "$WORK/orig_mmx64.efi" 2>/dev/null || true

rm -rf "$ISO_ROOT/EFI/BOOT"
mkdir -p "$ISO_ROOT/EFI/BOOT/icons" "$ISO_ROOT/EFI/BOOT/drivers_x64"
cp -f "$WS/refind/BOOTX64.EFI" "$ISO_ROOT/EFI/BOOT/BOOTX64.EFI"
cp -f "$WS/refind/BOOTIA32.EFI" "$ISO_ROOT/EFI/BOOT/BOOTIA32.EFI"
cp -f "$WORK/orig_grubx64.efi" "$ISO_ROOT/EFI/BOOT/grubx64.efi"
[ -f "$WORK/orig_mmx64.efi" ] && cp -f "$WORK/orig_mmx64.efi" "$ISO_ROOT/EFI/BOOT/mmx64.efi"
cp -f "$WS/refind/drivers_x64/"*.efi "$ISO_ROOT/EFI/BOOT/drivers_x64/"
cp -a "$WS/refind/icons/." "$ISO_ROOT/EFI/BOOT/icons/"
cp -f "$WS/overlays/boot/refind.conf" "$ISO_ROOT/EFI/BOOT/refind.conf"

log "[6/7] Rebuilding 16 MiB FAT32 ESP image (efi.img) with Touchscreen rEFInd + GRUB fallback"
EFI_IMG="$ISO_ROOT/efi.img"
rm -f "$EFI_IMG"
truncate -s 16M "$EFI_IMG"
mformat -i "$EFI_IMG" -F -v "EFI" ::
mmd -i "$EFI_IMG" ::EFI ::EFI/BOOT ::EFI/BOOT/icons ::EFI/BOOT/drivers_x64
mcopy -i "$EFI_IMG" "$ISO_ROOT/EFI/BOOT/BOOTX64.EFI" ::EFI/BOOT/BOOTX64.EFI
mcopy -i "$EFI_IMG" "$ISO_ROOT/EFI/BOOT/BOOTIA32.EFI" ::EFI/BOOT/BOOTIA32.EFI
mcopy -i "$EFI_IMG" "$ISO_ROOT/EFI/BOOT/grubx64.efi" ::EFI/BOOT/grubx64.efi
mcopy -i "$EFI_IMG" "$ISO_ROOT/EFI/BOOT/refind.conf" ::EFI/BOOT/refind.conf
for f in "$ISO_ROOT/EFI/BOOT/drivers_x64"/*.efi; do
    [ -f "$f" ] && mcopy -i "$EFI_IMG" "$f" ::EFI/BOOT/drivers_x64/
done
for f in "$ISO_ROOT/EFI/BOOT/icons"/*; do
    [ -f "$f" ] && mcopy -i "$EFI_IMG" "$f" ::EFI/BOOT/icons/
done

log "[7/7] Generating hybrid UEFI + BIOS bootable ISO: $OUT_ISO"
STAMP=$(date -u +%Y%m%d%H%M%S00)
rm -f "$OUT_ISO" "$OUT_ISO.sha256"
xorriso -as mkisofs \
    -graft-points \
    --modification-date="$STAMP" \
    -b boot/grub/i386-pc/eltorito.img \
    -no-emul-boot -boot-load-size 4 -boot-info-table --grub2-boot-info \
    --grub2-mbr /usr/lib/grub/i386-pc/boot_hybrid.img \
    --efi-boot efi.img -efi-boot-part --efi-boot-image --protective-msdos-label \
    -r -iso-level 3 \
    -volid LINEAGE_PC \
    -o "$OUT_ISO" \
    "$ISO_ROOT"

sha256sum "$OUT_ISO" > "$OUT_ISO.sha256"
ls -lh "$OUT_ISO" "$OUT_ISO.sha256"
cat "$OUT_ISO.sha256"
echo "SUCCESS! Yoga Book LineageOS 24 PC ISO built at: $OUT_ISO"
