# Lenovo Yoga Book LineageOS 24.0 PC (`lineage_pc_x86_64`)

Custom LineageOS 24.0 (Android 17) distribution builder, kernel packages, hardware HALs, firmware, overlays, and bootloader tooling tailored for the **Lenovo Yoga Book** (`YB1-X91L`, `YB1-X90F`, `YB1-X91F`, Cherry Trail Atom x5-Z8550).

Built on top of upstream [`mateusseiboth/android_device_pc_x86_64`](https://github.com/mateusseiboth/android_device_pc_x86_64) (`lineage-24.0`) and base `lineage-pc-gapps-*.iso` releases from SourceForge [`capivaos`](https://sourceforge.net/projects/capivaos/).

## Features & Hardware Support

- **Multi-Kernel Boot (`rEFInd` + `GRUB` fallback):**
  - Default **Linux 7.4** (`bundle/kernel/kernel-7.4`) + flattened modules (`modules_74_flat.tar.xz`)
  - Secondary **Linux 6.18.21** (`bundle/kernel/kernel-6.18.21`) + flattened modules (`modules_618_flat.tar.xz`)
  - Fallback stock **7.2** modules preserved inside `/vendor/lib/modules-7.2`
- **Camera (`AtomISP` `ov8858` + `wv517s` VCM & `ov2740`):**
  - Custom `libcamera_atomisp_shim.so` (`src/camera_atomisp_shim.c`) converting `YU12` to `MJPG` for `ExternalCameraProvider`
  - Hardware-first AE (`VBLANK` + `EXPOSURE` + `ANALOGUE_GAIN`), smooth Reinhard tone curve, temporal EMA + 3×3 bilateral denoiser, grey-world AWB, and `wv517s` contrast autofocus
  - `ApertureAuxOverlay.apk` & `/dev/v4l-subdev*` uevent permissions
- **Cellular Modem (`Intel XMM7260`):**
  - Custom AIDL `IRadio` HAL service (`src/radio_xmm7260/`, `android.hardware.radio-service.xmm7260`) over Linux `cdc-wdm` / MBIM (`wwan0`)
  - Telephony RRO overlays (`src/telephony_overlays/`) + feature XML + APNs (`overlays/system/product/etc/apns-conf.xml`)
- **Wi-Fi, Bluetooth, Audio, Halo Keyboard & Sensors:**
  - Broadcom `BCM4356` Wi-Fi firmware/NVRAM board mappings (`bundle/firmware/brcm/`) and `BCM4356A2.hcd` Bluetooth firmware + HAL
  - `chtrt5677` audio firmware (`fw_sst_22a8.bin`), UCM2 profiles, `mixer_paths.xml`, static `tinymix`, and init setup scripts
  - Halo Keyboard userspace daemon (`halo-keyboard-handler`), configs, IDC maps, and `iio` / sensor udev rules + panel/accel orientation properties
- **Boot & Installer Tooling:**
  - Patched static `pc-init` (`src/pc_init.c`), touchscreen-friendly `rEFInd` (`refind/`), eMMC partition installer (`overlays/initrd/erase_and_install.sh`), Balena image builder (`build_balena_img.sh`), and direct USB flasher (`flash_usb_yogabook.sh`).

## Building Locally

Prerequisites: `docker`, `p7zip-full`, `xorriso`, `mtools`, `e2fsprogs`, `grub-pc-bin` (for `/usr/lib/grub/i386-pc/boot_hybrid.img`), `xz-utils`, `cpio`, `gzip`, `python3`.

```bash
BASE_ISO=/path/to/lineage-pc-gapps.iso bash ./build_yogabook_pc_iso.sh
```

The built ISO and checksum are written to `out/lineage-pc-24.0-yogabook-gapps.iso` and `out/lineage-pc-24.0-yogabook-gapps.iso.sha256`.

## Automated GitHub ISO Build

GitHub Actions (`.github/workflows/build-iso.yml`) automatically builds the ISO on pushes to `main`, version tags (`v*`), or manual **Run workflow** dispatch, and publishes the output to **GitHub Releases**.

Because GitHub Releases caps single release assets at 2 GiB, larger ISOs are uploaded as 1900 MiB multi-part files (`*.iso.part.00`, `*.iso.part.01`, ...). Reassemble and verify after downloading all files from the Release:

```bash
sha256sum -c SHA256SUMS.parts
cat lineage-pc-24.0-yogabook-gapps.iso.part.* > lineage-pc-24.0-yogabook-gapps.iso
sha256sum -c lineage-pc-24.0-yogabook-gapps.iso.sha256
```
