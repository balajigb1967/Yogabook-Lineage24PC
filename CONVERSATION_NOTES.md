# Yoga Book LineageOS 24 PC (`lineage-pc`) Session Notes & Status

- **Workspace:** `/home/balaji/yogabook-lineage-pc`
- **Source Conversation ID:** `444e45ee-6f4e-4a12-985c-7530ee5f17c8`
- **Transcript Archive:** `/home/balaji/yogabook-lineage-pc/conversation_logs/lineage_pc_transcript.jsonl`
- **Upstream Device Tree:** `/home/balaji/yogabook-lineage-pc/upstream_device_tree` (`https://github.com/mateusseiboth/android_device_pc_x86_64`)
- **Base ISO:** `/home/balaji/Downloads/lineage-pc-gapps-20261130-2136.iso`

---

## Build Artifacts & Scripts
- **Build Script (ISO):** `/home/balaji/yogabook-lineage-pc/build_yogabook_pc_iso.sh`
  - Output ISO: `/home/balaji/yogabook-lineage-pc/out/lineage-pc-24.0-yogabook-gapps.iso` (`4.7G`, SHA-256 `584926f41508151987efe422e0195b783ce1ed7b9929fd0d89e552a70b60524e`)
- **Build Script (BalenaEtcher MBR Image):** `/home/balaji/yogabook-lineage-pc/build_balena_img.sh`
  - Output IMG: `/home/balaji/yogabook-lineage-pc/out/lineage-pc-24.0-yogabook-gapps-balena.img` (`4.86 GiB`, SHA-256 `e65c5298f3a7a70fc455814c4de13895e256bf336392862e3bfe244182af69e3`)
- **Direct USB Flasher:** `/home/balaji/yogabook-lineage-pc/flash_usb_yogabook.sh` (MBR: 512M FAT32 `LINEAGE_PC` + ext4 `LINEAGE_DATA`)

## Integrated Yoga Book Patches
- **Kernel:** `6.18.21-zenith-g23388552970f-dirty` + all 4,834 flattened `.ko` modules (`/vendor/lib/modules/`) + `7.2.15-lineage-pc` fallback (`lineage/kernel-pc-stock`)
- **Wi-Fi (`brcmfmac`):** `brcmfmac4356-pcie.*` + `cyfmac4356-pcie.*` + Lenovo `YB1-X91L`/`X90F`/`X91F` NVRAM aliases in both `initrd.img` and `/vendor/firmware/`
- **Bluetooth:** `BCM4356A2.hcd` + `8250_lpss` / `hci_uart` / `btbcm` + native non-AVX `android.hardware.bluetooth-service.default`
- **Audio (`chtrt5677`):** Static `/vendor/bin/tinymix` (compiled from `/home/balaji/yogabook-lineage-pc/src/tinymix.c`), `/vendor/bin/i2ctransfer -> toybox_vendor`, `fw_sst_22a8.bin`, ALSA UCM2, `blocklist snd_hdmi_lpe_audio`, updated `pc-audio.sh` & `yogabook_audio_init.sh`
- **Halo Keyboard & Sensors:** Static `halo-keyboard-handler`, `halo-keyboard-start.sh`, `config/*`, `.idc` files, `61-yogabook-sensors.{rules,hwdb}`, `ORIENTATION_90`, `lcd_density=220`
- **Auto-ADB:** `ro.adb.secure=0` in `/system/system_ext/etc/build.prop`, `/vendor/etc/adb_keys`, `androidboot.pc.adb=1`, `service.adb.tcp.port=5555`

---

## Known Findings from Live Boot Test (2026-12-01)
1. **Entry 2 (`pc.persist=1`):** Prompts for image size on `tty0` (60s wait) and creates an 8 GiB `LineageOS/userdata.img` via `fsync`, which appears stalled/blank over slow USB 2.0 writes.
2. **Entry 3 (Live Debug):** Booted to Android (`pc.live=1`, 2 GiB RAM `tmpfs` `/data`).
3. **KernelSU:** Not working because `kernel-6.18.21` (`kernel-zenith/.config`) does not have `CONFIG_KSU` compiled in. Needs a KernelSU-enabled kernel build.
4. **Chrome & Microsoft Edge vs Default Browser:**
   - Default Browser works (uses `lineage-pc`'s 64-bit system WebView built without AVX).
   - Chrome failing to install on Live mode is typically caused by `2 GiB` RAM `tmpfs` `/data` filling up after GApps/APEX decompression, or ABI/Play Store split issues.
   - Edge failing to load is typically caused by Chromium's non-WebView native libraries (`SIGILL` on Cherry Trail Atom missing AVX, or ARM `libndk_translation` sandbox compatibility).
