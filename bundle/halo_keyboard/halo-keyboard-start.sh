#!/system/bin/sh
# Lenovo Yoga Book Halo Keyboard + Dual DRV2604 Haptics launcher for Android

CFG=/vendor/etc/halo-keyboard
KBD_LED=/sys/class/leds/ybwmi::kbd_backlight
DPMS_SYS=/sys/class/drm/card0-DSI-1/dpms

log_halo() {
    log -t halo_keyboard "$*"
    echo "[HaloKeyboard] $*" > /dev/kmsg
}

is_display_off() {
    [ -r "$DPMS_SYS" ] || return 1
    read -r dpms < "$DPMS_SYS" 2>/dev/null || return 1
    [ "$dpms" = "Off" ]
}

ensure_backlight_minimum() {
    is_display_off && return 0
    [ -r "$KBD_LED/brightness" ] && [ -r "$KBD_LED/max_brightness" ] || return 0
    b=$(cat "$KBD_LED/brightness" 2>/dev/null)
    m=$(cat "$KBD_LED/max_brightness" 2>/dev/null)
    case "$b:$m" in
        [0-9]*:[0-9]*)
            [ "$m" -gt 0 ] || return 0
            min=$(((m + 4) / 5))
            if [ "$b" -lt "$min" ]; then
                echo "$min" > "$KBD_LED/brightness" 2>/dev/null || true
            fi
            ;;
    esac
}

sync_kbd_backlight_with_display() {
    last_dpms=""
    saved_b=""
    pending_restore=0
    wake_ticks=0
    while true; do
        if read -r dpms < "$DPMS_SYS" 2>/dev/null; then
            if [ "$dpms" = "Off" ]; then
                wake_ticks=0
                if read -r b < "$KBD_LED/brightness" 2>/dev/null; then
                    case "$b" in
                        [1-9]|[1-9][0-9]*)
                            saved_b="$b"
                            pending_restore=1
                            echo 0 > "$KBD_LED/brightness" 2>/dev/null || true
                            ;;
                    esac
                fi
            elif [ "$dpms" = "On" ]; then
                if [ "$last_dpms" = "Off" ]; then
                    pending_restore=1
                    wake_ticks=0
                fi
                if [ "$pending_restore" -eq 1 ]; then
                    if find_goodix_event >/dev/null 2>&1; then
                        if [ -n "$saved_b" ]; then
                            echo "$saved_b" > "$KBD_LED/brightness" 2>/dev/null || true
                        else
                            ensure_backlight_minimum
                        fi
                        pending_restore=0
                        wake_ticks=0
                    else
                        wake_ticks=$((wake_ticks + 1))
                        if [ "$wake_ticks" -ge 6 ]; then
                            pending_restore=0
                            wake_ticks=0
                        fi
                    fi
                fi
            fi
            last_dpms="$dpms"
        fi
        sleep 0.5
    done
}

find_goodix_event() {
    for evdir in /sys/class/input/event*; do
        [ -e "$evdir/device/name" ] || continue
        name=$(cat "$evdir/device/name" 2>/dev/null)
        if [ "$name" = "Goodix Capacitive TouchScreen" ]; then
            basename "$evdir"
            return 0
        fi
    done
    return 1
}

link_vibrators() {
    right_ev=""
    left_ev=""
    for evdir in /sys/class/input/event*; do
        [ -L "$evdir/device" ] || continue
        target=$(readlink -f "$evdir/device" 2>/dev/null)
        case "$target" in
            *DRV2604:00*|*drv2604l.0*)
                right_ev=$(basename "$evdir")
                ;;
            *DRV2604:01*|*drv2604l.1*)
                left_ev=$(basename "$evdir")
                ;;
        esac
    done
    if [ -n "$right_ev" ]; then
        ln -sf "/dev/input/$right_ev" /dev/right_vibrator
        chmod 0660 "/dev/input/$right_ev" 2>/dev/null || true
    fi
    if [ -n "$left_ev" ]; then
        ln -sf "/dev/input/$left_ev" /dev/left_vibrator
        chmod 0660 "/dev/input/$left_ev" 2>/dev/null || true
    fi
    log_halo "Haptics: right=/dev/input/$right_ev left=/dev/input/$left_ev"
}

silence_raw_goodix_idc() {
    idc_dir=/data/system/devices/idc
    [ -d "$idc_dir" ] || return 0
    for f in "$idc_dir/Vendor_0416_Product_2396.idc" "$idc_dir/Vendor_0416_Product_2396_Version_2003.idc"; do
        if [ ! -f "$f" ] || ! grep -q '^device.disabled = 1$' "$f" 2>/dev/null; then
            printf '# Disabled by Halo keyboard service\ndevice.disabled = 1\n' > "$f" 2>/dev/null || true
            chmod 0644 "$f" 2>/dev/null || true
        fi
    done
}

cleanup_pidfile() {
    if [ -r "$1" ]; then
        p=$(cat "$1" 2>/dev/null || true)
        case "$p" in
            [0-9]*)
                if [ "$p" != "$$" ]; then
                    kill "$p" 2>/dev/null || true
                fi
                ;;
        esac
    fi
}

cleanup_pidfile /dev/halo_keyboard.pid
cleanup_pidfile /dev/halo_handler.pid
cleanup_pidfile /dev/halo_backlight.pid
echo "$$" > /dev/halo_keyboard.pid
trap 'cleanup_pidfile /dev/halo_handler.pid; cleanup_pidfile /dev/halo_backlight.pid; rm -f /dev/halo_keyboard.pid /dev/halo_handler.pid /dev/halo_backlight.pid; exit 0' INT TERM

sync_kbd_backlight_with_display &
echo "$!" > /dev/halo_backlight.pid

# Initial short wait on cold boot for Goodix surface
i=0
ev=""
while [ "$i" -lt 30 ]; do
    ev=$(find_goodix_event) && break
    sleep 0.5
    i=$((i + 1))
done

if [ -z "$ev" ]; then
    log_halo "Goodix Capacitive TouchScreen not present at boot"
fi

silence_raw_goodix_idc

# Supervise halo-keyboard-handler across Pen/Keyboard mode switches
while true; do
    ev=$(find_goodix_event)
    if [ -n "$ev" ]; then
        ensure_backlight_minimum
        ln -sf "/dev/input/$ev" /dev/halo_keyboard
        ln -sf "/dev/input/$ev" /dev/touch_keyboard
        chmod 0660 "/dev/input/$ev" 2>/dev/null || true
        link_vibrators
        log_halo "Starting halo-keyboard-handler on /dev/input/$ev"
        /vendor/bin/halo-keyboard-handler --config-directory "$CFG" -m 1.0 -D 12 "$@" >/dev/kmsg 2>&1 &
        hpid=$!
        echo "$hpid" > /dev/halo_handler.pid
        wait "$hpid"
        rc=$?
        rm -f /dev/halo_handler.pid
        log_halo "halo-keyboard-handler exited ($rc)"
    fi
    sleep 2
done
