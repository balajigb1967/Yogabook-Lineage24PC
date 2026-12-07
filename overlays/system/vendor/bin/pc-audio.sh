#!/system/bin/sh
# Sound at boot (init.pc.rc, post-fs, in the background) with Lenovo Yoga Book Cherry Trail support.
export PATH=/vendor/bin:/system/bin:/vendor/xbin:/system/xbin

log() { echo "pc-audio: $*" > /dev/kmsg; }

is_analog() {
    [ -d "$1/codec97#0" ] && return 0
    for codec in "$1"/codec#*; do
        [ -f "$codec" ] && grep -m1 '^Codec:' "$codec" | grep -qviE 'hdmi|displayport' && return 0
    done
    case "$(cat "$1/id" 2>/dev/null)" in
        sof*|cht*|byt*) return 0 ;;
    esac
    return 1
}

widen_vm_buffer() {
    case "$(cat /sys/class/dmi/id/sys_vendor 2>/dev/null)" in
        "VMware, Inc."|"innotek GmbH"|"Oracle Corporation") ;;
        *) return ;;
    esac
    setprop ro.hardware.audio.tinyalsa.period_count 4
    setprop ro.hardware.audio.tinyalsa.period_size_multiplier 2
    log "virtual machine: ALSA buffer of 4 periods, twice the HAL's size"
}

find_analog() {
    for card in /proc/asound/card[0-9]*; do
        is_analog "$card" && { echo "${card#/proc/asound/card}"; return; }
    done
}

wait_for_cards() {
    previous=- quiet=0
    for _ in $(seq 40); do
        now=$(ls /proc/asound/card*/codec#* /proc/asound/card*/id 2>/dev/null)
        [ "$now" = "$previous" ] && quiet=$((quiet + 1)) || quiet=0
        [ $quiet -ge 4 ] && return
        previous=$now
        sleep 0.5
    done
}

wait_for_card0() {
    for _ in $(seq 40); do
        if [ -f /proc/asound/card0/id ]; then
            case "$(cat /proc/asound/card0/id 2>/dev/null)" in
                cht*|byt*|sof*) return ;;
            esac
            ls /proc/asound/card0/codec#* >/dev/null 2>&1 && return
        fi
        sleep 0.25
    done
}

move_to_card0() {
    analog_device=$(readlink -f "/sys/class/sound/card$1/device")
    analog_driver=$(readlink -f "/sys/class/sound/card$1/device/driver")
    others=
    for n in $(seq 0 "$1"); do
        device=$(readlink -f "/sys/class/sound/card$n/device")
        driver=$(readlink -f "/sys/class/sound/card$n/device/driver")
        [ -n "$driver" ] || continue
        echo "${device##*/}" > "$driver/unbind"
        [ "$n" = "$1" ] || others="$others $driver/bind:${device##*/}"
    done
    echo "${analog_device##*/}" > "$analog_driver/bind"
    wait_for_card0
    for other in $others; do
        echo "${other#*:}" > "${other%%:*}"
    done
}

probe_again() {
    driver=/sys/bus/pci/drivers/snd_hda_intel
    again=
    for device in "$driver"/0000:*; do
        [ -e "$device" ] || continue
        ls -d "$device"/sound/card* >/dev/null 2>&1 && continue
        echo "${device##*/}" > "$driver/unbind"
        echo "${device##*/}" > "$driver/bind"
        again="$again ${device##*/}"
    done
    [ -n "$again" ] && log "probed again:$again" && wait_for_cards
}

publish_mic() {
    pcm=$(grep -l '^id: DMIC$' /proc/asound/card0/pcm*c/info 2>/dev/null | head -n 1)
    [ -n "$pcm" ] || pcm=$(ls /proc/asound/card0/pcm*c/info 2>/dev/null | head -n 1)
    [ -n "$pcm" ] || return 0
    device=${pcm%c/info}
    device=${device##*/pcm}
    mic="CARD_0_DEV_$device"
    setprop vendor.audio.mic.alsa "$mic"
    log "built-in microphone on $mic"
}

widen_vm_buffer

# Pre-load Yoga Book SST & RT5677 audio modules if not already built-in
for mod in snd-intel-dspcfg snd-intel-sst-core snd-intel-sst-acpi snd-soc-sst-atom-hifi2-platform \
           snd-soc-rl6231 snd-soc-rt5677 snd-soc-rt5677-spi snd-soc-ts3a227e snd-soc-sst-cht-rt5677; do
    /system/bin/modprobe -d /vendor/lib/modules -q "$mod" 2>/dev/null || true
done

# Initialize Yoga Book SST/RT5677 clocks & GPIOs early
[ -x /vendor/bin/yogabook_audio_init.sh ] && /vendor/bin/yogabook_audio_init.sh 0 || true

wait_for_cards
probe_again
card=$(find_analog)
if [ -z "$card" ]; then
    log "no analog sound card"
else
    if [ "$card" != 0 ]; then
        log "card $card ($(cat /proc/asound/card$card/id)) becomes card 0"
        move_to_card0 "$card"
        wait_for_cards
    fi
    case "$(cat /proc/asound/card0/id 2>/dev/null)" in
        cht*|byt*)
            [ -x /vendor/bin/yogabook_audio_init.sh ] && /vendor/bin/yogabook_audio_init.sh 0 || true
            publish_mic
            ;;
        *)
            publish_mic
            log "card 0 is $(cat /proc/asound/card0/id): $(/vendor/bin/pc-mixer 0 | tr '\n' ' ')"
            ;;
    esac
    [ "$(getprop init.svc.vendor.audio-hal-aidl)" = running ] && setprop ctl.restart vendor.audio-hal-aidl
fi

# Load HDMI LPE audio after chtrt5677 has claimed card 0
if [ -f /vendor/lib/modules/snd-hdmi-lpe-audio.ko ] && [ ! -d /sys/module/snd_hdmi_lpe_audio ]; then
    insmod /vendor/lib/modules/snd-hdmi-lpe-audio.ko 2>/dev/null || true
fi
exit 0
