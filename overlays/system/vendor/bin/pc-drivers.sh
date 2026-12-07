#!/system/bin/sh
# Drivers ready before the framework starts (init.pc.rc, post-fs).
modules=/vendor/lib/modules

grep -E '^alias (fs-|net-pf-|rtnl-link-|crypto-|nft-|nf-|ipt_|ip6t_|xt_|tcp-|bt-proto-|snd-)' \
    $modules/modules.alias | cut -d' ' -f2 | grep -v '[*?[]' > /dev/pc-modules.byname

/system/bin/modprobe -d $modules cfg80211 2>/dev/null || true

# Yoga Book Cherry Trail platform drivers (LPSS UART/PWM, Halo Keyboard, ISH Sensors, Wi-Fi, BT)
# Note: brcmfmac-wcc/cyw/bca are loaded before brcmfmac so fwvid attaches without a request_module race.
for mod in dw_dmac_core 8250_lpss pwm-lpss pwm-lpss-pci pwm-lpss-platform \
           lenovo-yogabook industrialio kfifo_buf industrialio-triggered-buffer \
           hid-sensor-trigger hid-sensor-iio-common intel-ishtp intel-ish-ipc \
           intel-ishtp-hid hid-sensor-hub hid-sensor-accel-3d hid-sensor-rotation \
           hid-sensor-als hid-sensor-custom-intel-hinge \
           intel-xhci-usb-role-switch \
           brcmutil brcmfmac-wcc brcmfmac-cyw brcmfmac-bca brcmfmac \
           btbcm hci_uart r8152; do
    /system/bin/modprobe -d $modules -q "$mod" 2>/dev/null || true
done

# Unbind Yoga Book keyboard-base & duplicate-hub accelerometers so Android uses only the display sensor (.10.auto)
for acc in HID-SENSOR-200073.11.auto HID-SENSOR-200073.19.auto HID-SENSOR-200073.20.auto; do
    [ -e "/sys/bus/platform/drivers/hid_sensor_accel_3d/$acc" ] && \
        echo "$acc" > /sys/bus/platform/drivers/hid_sensor_accel_3d/unbind 2>/dev/null || true
done

[ -d /sys/module/iwlwifi ] && /system/bin/modprobe -a -d $modules iwlmvm iwldvm iwlmld 2>/dev/null || true
[ -d /sys/module/brcmfmac ] && /system/bin/modprobe -a -d $modules brcmfmac-wcc brcmfmac-cyw brcmfmac-bca 2>/dev/null || true

# A laptop's second GPU from NVIDIA, a 3D controller only (PCI class 0x0302: no outputs), draws nothing
# here, and with nouveau bound it can steal card0.
for gpu in /sys/bus/pci/drivers/nouveau/0000:*; do
    [ "$(cat "$gpu/class" 2>/dev/null)" = 0x030200 ] && echo "${gpu##*/}" > /sys/bus/pci/drivers/nouveau/unbind
done
for gpu in /sys/bus/pci/devices/0000:*; do
    [ "$(cat "$gpu/vendor" 2>/dev/null)" = 0x10de ] || continue
    [ "$(cat "$gpu/class" 2>/dev/null)" = 0x030200 ] || continue
    [ -e "$gpu/driver" ] && continue
    echo auto > "$gpu/power/control" 2>/dev/null || true
    bridge=$(readlink -f "$gpu/..")
    [ -w "$bridge/power/control" ] && echo auto > "$bridge/power/control" 2>/dev/null || true
done

/system/bin/modprobe -a -d $modules efivarfs uinput vhost_net 2>/dev/null || true
/system/bin/modprobe -a -d $modules btbcm hci_uart extcon-intel-cht-wc bq25890_charger ac 2>/dev/null || true
/system/bin/modprobe -a -d $modules wv517s ov2740 ov8858 atomisp_gmin_platform atomisp 2>/dev/null || true
/system/bin/modprobe -a -d $modules cdc_mbim cdc_acm wwan 2>/dev/null || true

printf '\000\000\000\000\000\003\000\000' > /dev/rfkill 2>/dev/null || true
for radio in /sys/class/rfkill/rfkill*; do
    [ -e "$radio/soft" ] && echo 0 > "$radio/soft" 2>/dev/null || true
done

for proto in /sys/bus/serio/devices/serio*/protocol; do
    [ "$(cat "$proto" 2>/dev/null)" = VirtualPS/2 ] && echo -n imps > "$proto"
done
exit 0
