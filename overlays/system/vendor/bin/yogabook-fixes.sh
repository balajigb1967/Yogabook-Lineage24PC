#!/system/bin/sh
# Lenovo Yoga Book YB1-X91L / YB1-X90F Post-Boot Bringup Script
export PATH=/vendor/bin:/system/bin:/vendor/xbin:/system/xbin

log() {
    echo "[YogaBookBringup] $*" > /dev/kmsg 2>/dev/null
    echo "[YogaBookBringup] $*"
}

log "Applying Yoga Book post-boot hardware & Android settings..."

# Ensure debugfs is mounted
if [ ! -d /sys/kernel/debug/clk ]; then
    mount -t debugfs none /sys/kernel/debug 2>/dev/null || true
fi

# Unblock all rfkill devices (Wi-Fi + BT)
printf '\000\000\000\000\000\003\000\000' > /dev/rfkill 2>/dev/null || true
for radio in /sys/class/rfkill/rfkill*; do
    [ -e "$radio/soft" ] && echo 0 > "$radio/soft" 2>/dev/null || true
done

# Ensure Wi-Fi interface (wlan0) is present; if brcmfmac module hit a probe race, reload cleanly
if [ ! -d /sys/class/net/wlan0 ]; then
    echo 1 > /sys/bus/pci/rescan 2>/dev/null || true
    if [ -f /vendor/lib/modules/brcmfmac.ko ]; then
        rmmod brcmfmac_wcc brcmfmac_cyw brcmfmac_bca brcmfmac 2>/dev/null || true
        /system/bin/modprobe -a -d /vendor/lib/modules -q brcmutil brcmfmac-wcc brcmfmac-cyw brcmfmac-bca brcmfmac 2>/dev/null || true
    fi
    sleep 1
fi

for radio in /sys/class/rfkill/rfkill*; do
    [ -e "$radio/soft" ] && echo 0 > "$radio/soft" 2>/dev/null || true
done

# If wpa_supplicant is not running and left stale sockets, clean them before enabling Wi-Fi
if [ -d /sys/class/net/wlan0 ]; then
    if ! pidof wpa_supplicant >/dev/null 2>&1; then
        rm -f /data/vendor/wifi/wpa/sockets/* 2>/dev/null || true
    fi
    /system/bin/cmd wifi set-wifi-enabled enabled 2>/dev/null || true
else
    log "WARNING: wlan0 not present after PCI rescan / brcmfmac load"
fi

# Ensure pre-authorized ADB keys are installed cleanly
if [ -f /vendor/etc/adb_keys ]; then
    mkdir -p /data/misc/adb 2>/dev/null || true
    if [ ! -f /data/misc/adb/adb_keys ] || ! grep -qFf /vendor/etc/adb_keys /data/misc/adb/adb_keys 2>/dev/null; then
        cat /vendor/etc/adb_keys >> /data/misc/adb/adb_keys 2>/dev/null || true
    fi
    chmod 0750 /data/misc/adb 2>/dev/null || true
    chmod 0640 /data/misc/adb/adb_keys 2>/dev/null || true
    chown 1000:2000 /data/misc/adb /data/misc/adb/adb_keys 2>/dev/null || true
fi

# Unbind keyboard-base & duplicate-hub accelerometers if ueventd bound them late
for acc in HID-SENSOR-200073.11.auto HID-SENSOR-200073.19.auto HID-SENSOR-200073.20.auto; do
    [ -e "/sys/bus/platform/drivers/hid_sensor_accel_3d/$acc" ] && \
        echo "$acc" > /sys/bus/platform/drivers/hid_sensor_accel_3d/unbind 2>/dev/null || true
done

# Sensors, lid switch, auto-rotation, and desktop freeform settings
setprop vendor.sensors.composite.device_orientation.rotation_offset 90
setprop ro.vendor.sensors.iio.accel.order 1,0,2
setprop ro.vendor.sensors.iio.accel.scale 0.00980665
setprop persist.vendor.pc.sensors.accel_mount_matrix "0,-1,0;1,0,0;0,0,1"
setprop ctl.restart vendor.sensors-pc

settings put global adb_enabled 1 2>/dev/null || true
settings put global lid_behavior 1 2>/dev/null || true
settings put system accelerometer_rotation 1 2>/dev/null || true
settings put global development_settings_enabled 1 2>/dev/null || true
settings put global enable_freeform_support 1 2>/dev/null || true
settings put global force_resizable_activities 1 2>/dev/null || true

# Ensure persistent Taskbar (3-button mode keeps Taskbar visible instead of 0px gestural height)
if [ "$(settings get secure yb_taskbar_init 2>/dev/null)" != "1" ]; then
    cmd overlay enable-exclusive com.android.internal.systemui.navbar.threebutton 2>/dev/null || true
    cmd overlay enable-exclusive --user 10 com.android.internal.systemui.navbar.threebutton 2>/dev/null || true
    settings put secure yb_taskbar_init 1 2>/dev/null || true
fi

# Expose AtomISP V4L2 sensor subdevs to cameraserver/camera group for AE/AWB control
for sd in /dev/v4l-subdev*; do
    [ -c "$sd" ] && chmod 0660 "$sd" 2>/dev/null || true
    [ -c "$sd" ] && chown system:camera "$sd" 2>/dev/null || true
done

# Verify Halo Keyboard daemon is running
if ! pgrep -f halo-keyboard-handler >/dev/null 2>&1; then
    start yogabook_halo 2>/dev/null || true
fi

# Keep xHCI (0000:00:14.0) awake for XMM7260 SSIC LTE modem and ensure /dev/cdc-wdm0 exists synchronously
if [ -w /sys/bus/pci/devices/0000:00:14.0/power/control ]; then
    echo on > /sys/bus/pci/devices/0000:00:14.0/power/control 2>/dev/null || true
fi
i=0
while [ "$i" -lt 20 ]; do
    if [ -r /sys/class/usbmisc/cdc-wdm0/dev ]; then
        if [ -w /sys/bus/pci/devices/0000:00:14.0/power/control ]; then
            echo on > /sys/bus/pci/devices/0000:00:14.0/power/control 2>/dev/null || true
        fi
        if [ ! -c /dev/cdc-wdm0 ]; then
            IFS=: read maj min < /sys/class/usbmisc/cdc-wdm0/dev
            case "$maj:$min" in
                [0-9]*:[0-9]*)
                    rm -f /dev/cdc-wdm0 2>/dev/null || true
                    mknod -m 0660 /dev/cdc-wdm0 c "$maj" "$min" 2>/dev/null || true
                    chown radio:radio /dev/cdc-wdm0 2>/dev/null || true
                    log "Created /dev/cdc-wdm0 ($maj:$min) for XMM7260 MBIM"
                    ;;
            esac
        fi
        break
    fi
    sleep 1
    i=$((i + 1))
done

log "Yoga Book post-boot bringup completed."
exit 0
