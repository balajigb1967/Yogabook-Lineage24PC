#!/system/bin/sh
# Lenovo Yoga Book Audio Initialization Script (Intel SST + RT5677)
export PATH=/vendor/bin:/system/bin:/vendor/xbin:/system/xbin

LOCK_DIR=/dev/.yogabook_audio_init.lock
if ! mkdir "$LOCK_DIR" 2>/dev/null; then
    echo "[YogabookAudio] Init already running, skipping duplicate invocation" > /dev/kmsg 2>/dev/null
    exit 0
fi
trap 'rmdir "$LOCK_DIR" 2>/dev/null' EXIT

log_kmsg() {
    echo "[YogabookAudio] $*" > /dev/kmsg 2>/dev/null
    echo "[YogabookAudio] $*"
}

TINYMIX_BIN=""
for cand in /vendor/bin/tinymix /system/bin/tinymix2 /system/bin/tinymix; do
    if [ -x "$cand" ]; then
        TINYMIX_BIN="$cand"
        break
    fi
done

CARD="${1:-}"
if [ -z "$CARD" ]; then
    for c in /proc/asound/card[0-9]*; do
        [ -f "$c/id" ] || continue
        case "$(cat "$c/id" 2>/dev/null)" in
            cht*|byt*)
                CARD="${c#/proc/asound/card}"
                break
                ;;
        esac
    done
fi
[ -n "$CARD" ] || CARD=0

run_mix() {
    local ctl="$1"
    shift
    [ -n "$TINYMIX_BIN" ] || return 0
    "$TINYMIX_BIN" -D "$CARD" "$ctl" "$@" >/dev/null 2>&1 || true
}

log_kmsg "Initializing Audio Hardware (target card=$CARD)..."

# 1. Mount debugfs if not mounted
if [ ! -d /sys/kernel/debug/clk ]; then
    mount -t debugfs none /sys/kernel/debug 2>/dev/null || true
fi

# 2. Enable Master Clock (Platform Clock 3 @ 19.2MHz)
if [ -f /sys/kernel/debug/clk/pmc_plt_clk_3/clk_prepare_enable ]; then
    echo 1 > /sys/kernel/debug/clk/pmc_plt_clk_3/clk_prepare_enable 2>/dev/null || true
fi

# 3. Release RT5677 LDO/reset & enable Amp 1 via INT33FF:03 GPIOs
BASE=""
for chip in /sys/class/gpio/gpiochip*; do
    if [ "$(cat "$chip/label" 2>/dev/null)" = "INT33FF:03" ]; then
        BASE=$(cat "$chip/base" 2>/dev/null)
        break
    fi
done

if [ -n "$BASE" ]; then
    for off in 18 25 48; do
        pin=$((BASE + off))
        [ -d "/sys/class/gpio/gpio${pin}" ] || echo "$pin" > /sys/class/gpio/export 2>/dev/null || true
        echo out > "/sys/class/gpio/gpio${pin}/direction" 2>/dev/null || true
        echo 1 > "/sys/class/gpio/gpio${pin}/value" 2>/dev/null || true
    done
fi

# 4. Enable Amp 2 via RT5677 GPIO +2
RT_BASE=""
for chip in /sys/class/gpio/gpiochip*; do
    if [ "$(cat "$chip/label" 2>/dev/null)" = "rt5677" ]; then
        RT_BASE=$(cat "$chip/base" 2>/dev/null)
        break
    fi
done

if [ -n "$RT_BASE" ]; then
    RT_PIN_2=$((RT_BASE + 2))
    [ -d "/sys/class/gpio/gpio${RT_PIN_2}" ] || echo "$RT_PIN_2" > /sys/class/gpio/export 2>/dev/null || true
    echo out > "/sys/class/gpio/gpio${RT_PIN_2}/direction" 2>/dev/null || true
    echo 1 > "/sys/class/gpio/gpio${RT_PIN_2}/value" 2>/dev/null || true
fi

# 5. Direct RT5677 differential output mode & amp GPIO register writes (bus 0..10 @ 0x2c)
RT_BUS=""
for dev in /sys/bus/i2c/devices/*-10ec5677* /sys/bus/i2c/devices/*-002c*; do
    [ -e "$dev" ] || continue
    case "$(cat "$dev/name" 2>/dev/null)" in
        *rt5677*|*10EC5677*)
            RT_BUS=$(basename "$dev" | cut -d- -f1)
            break
            ;;
    esac
done
[ -n "$RT_BUS" ] || RT_BUS=0

if [ -c "/dev/i2c-${RT_BUS}" ] && command -v i2ctransfer >/dev/null 2>&1; then
    i2ctransfer -f -y "$RT_BUS" w3@0x2c 0x01 0x53 0x00 >/dev/null 2>&1 || true
    i2ctransfer -f -y "$RT_BUS" w3@0x2c 0xc1 0x01 0x80 >/dev/null 2>&1 || true
fi

sleep 0.2

# 6. Wait up to 6s for chtrt5677 sound card
READY=0
i=0
while [ "$i" -lt 30 ]; do
    for c in /proc/asound/card[0-9]*; do
        [ -f "$c/id" ] || continue
        case "$(cat "$c/id" 2>/dev/null)" in
            cht*|byt*)
                CARD="${c#/proc/asound/card}"
                if [ -c "/dev/snd/controlC${CARD}" ]; then
                    READY=1
                    break 2
                fi
                ;;
        esac
    done
    i=$((i + 1))
    sleep 0.2
done

if [ "$READY" -ne 1 ]; then
    log_kmsg "ERROR: chtrt5677 sound card did not become ready in time"
    exit 1
fi

log_kmsg "Configuring ALSA DAPM & mixer routes on card $CARD ($(cat /proc/asound/card$CARD/id 2>/dev/null))..."

# 7. Unmute all playback stages (SST DSP + RT5677)
run_mix 'media0_in Volume 0 Switch' 1
run_mix 'media0_in Volume 0 Volume' 0 0
run_mix 'media0_in Gain 0 Switch' 1
run_mix 'media0_in Gain 0 Volume' 0 0
run_mix 'media1_in Gain 0 Switch' 1
run_mix 'media1_in Gain 0 Volume' 0 0
run_mix 'media3_in Gain 0 Switch' 1
run_mix 'media3_in Gain 0 Volume' 0 0
run_mix 'media0_out mix 0 media0_in Switch' 1
run_mix 'media0_out mix 0 media1_in Switch' 1
run_mix 'media0_out mix 0 media3_in Switch' 1
run_mix 'pcm0_in Gain 0 Switch' 1
run_mix 'pcm0_in Gain 0 Volume' 0 0
run_mix 'codec_out0 mix 0 pcm0_in Switch' 1
run_mix 'codec_out0 Gain 0 Switch' 1
run_mix 'codec_out0 Gain 0 Volume' 0 0
run_mix 'DAC1 Playback Volume' 127 127
run_mix 'DAC1 MIXL DAC1 Switch' 1
run_mix 'DAC1 MIXR DAC1 Switch' 1
run_mix 'Stereo DAC MIXL DAC1 L Switch' 1
run_mix 'Stereo DAC MIXR DAC1 R Switch' 1
run_mix 'OUT1 Playback Switch' 1
run_mix 'OUT2 Playback Switch' 1
run_mix 'Headphone Switch' 0
run_mix 'Speaker Switch' 1

# Clear stray modem loop switches
run_mix 'pcm1_out mix 0 modem_in Switch' 0
run_mix 'modem_out mix 0 pcm0_in Switch' 0
run_mix 'pcm0_out mix 0 codec_in0 Switch' 0

# Configure Microphone Recording paths & Boost
run_mix 'Int Mic Switch' 1
run_mix 'Stereo1 DMIC Mux' 'DMIC1'
run_mix 'Stereo1 ADC2 Mux' 'DMIC'
run_mix 'Sto1 ADC MIXL ADC2 Switch' 1
run_mix 'Sto1 ADC MIXR ADC2 Switch' 1
run_mix 'STO1 ADC Boost Volume' 2 2
run_mix 'ADC1 Capture Switch' 1 1
run_mix 'ADC1 Capture Volume' 45 45
run_mix 'codec_in0 Gain 0 Switch' 1
run_mix 'codec_in0 Gain 0 Volume' 0 0
run_mix 'pcm1_out mix 0 codec_in0 Switch' 1
run_mix 'pcm1_out Gain 0 Switch' 1
run_mix 'pcm1_out Gain 0 Volume' 0 0

log_kmsg "Audio hardware successfully configured on card $CARD!"
exit 0
