#!/system/bin/sh
# Lenovo Yoga Book Audio Initialization Script
# Compatible with both legacy tinymix and modern tinymix2 (Android 14 / LineageOS 24)

export PATH=/system/bin:/vendor/bin:/vendor/xbin:/system/xbin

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

# Determine mixer command (tinymix2 vs tinymix)
TINYMIX_BIN=""
if command -v tinymix2 >/dev/null 2>&1; then
    TINYMIX_BIN="$(command -v tinymix2)"
elif [ -x /system/bin/tinymix2 ]; then
    TINYMIX_BIN="/system/bin/tinymix2"
elif command -v tinymix >/dev/null 2>&1; then
    TINYMIX_BIN="$(command -v tinymix)"
elif [ -x /system/bin/tinymix ]; then
    TINYMIX_BIN="/system/bin/tinymix"
fi

run_mix() {
    local ctl="$1"
    shift
    if [ -n "$TINYMIX_BIN" ]; then
        if "$TINYMIX_BIN" --help 2>&1 | grep -q "tinymix \[options\] <command>"; then
            # tinymix2 syntax: tinymix2 -D 0 set "Control Name" val1 val2...
            "$TINYMIX_BIN" -D 0 set "$ctl" "$@" >/dev/null 2>&1
        else
            # classic tinymix syntax: tinymix -D 0 "Control Name" val1 val2...
            "$TINYMIX_BIN" -D 0 "$ctl" "$@" >/dev/null 2>&1
        fi
    fi
}

log_kmsg "Initializing Audio Hardware..."

# 1. Mount debugfs if not mounted
if [ ! -d /sys/kernel/debug/clk ]; then
    mount -t debugfs none /sys/kernel/debug 2>/dev/null
fi

# 2. Enable Master Clock (Platform Clock 3 @ 19.2MHz)
if [ -f /sys/kernel/debug/clk/pmc_plt_clk_3/clk_prepare_enable ]; then
    echo 1 > /sys/kernel/debug/clk/pmc_plt_clk_3/clk_prepare_enable 2>/dev/null
fi

# 3. Ensure Intel SST firmware is available
if [ -f /vendor/firmware/intel/fw_sst_22a8.bin ]; then
    mkdir -p /lib/firmware/intel /system/etc/firmware/intel 2>/dev/null
    [ ! -f /lib/firmware/intel/fw_sst_22a8.bin ] && cp /vendor/firmware/intel/fw_sst_22a8.bin /lib/firmware/intel/ 2>/dev/null
fi

# 4. Find GPIO base for INT33FF:03 (GPO3) and release RT5677 LDO/reset & enable Amp 1
BASE=""
for chip in /sys/class/gpio/gpiochip*; do
    if [ "$(cat "$chip/label" 2>/dev/null)" = "INT33FF:03" ]; then
        BASE=$(cat "$chip/base" 2>/dev/null)
        break
    fi
done

if [ -n "$BASE" ]; then
    PIN_18=$((BASE + 18))
    PIN_25=$((BASE + 25))
    PIN_48=$((BASE + 48))

    for pin in "$PIN_18" "$PIN_25" "$PIN_48"; do
        [ -d "/sys/class/gpio/gpio${pin}" ] || echo "$pin" > /sys/class/gpio/export 2>/dev/null
        echo out > "/sys/class/gpio/gpio${pin}/direction" 2>/dev/null
        echo 1 > "/sys/class/gpio/gpio${pin}/value" 2>/dev/null
    done
fi

# 5. Find GPIO base for rt5677 on-chip GPIOs (Amp 2 enable)
RT_BASE=""
for chip in /sys/class/gpio/gpiochip*; do
    if [ "$(cat "$chip/label" 2>/dev/null)" = "rt5677" ]; then
        RT_BASE=$(cat "$chip/base" 2>/dev/null)
        break
    fi
done

if [ -n "$RT_BASE" ]; then
    RT_PIN_2=$((RT_BASE + 2)) # Speaker Enable 2
    [ -d "/sys/class/gpio/gpio${RT_PIN_2}" ] || echo "$RT_PIN_2" > /sys/class/gpio/export 2>/dev/null
    echo out > "/sys/class/gpio/gpio${RT_PIN_2}/direction" 2>/dev/null
    echo 1 > "/sys/class/gpio/gpio${RT_PIN_2}/value" 2>/dev/null
fi

# 6. Direct hardware register writes via i2ctransfer (bus 0 @ 0x2c)
# Enable differential output mode (LOUT1/LOUT2) and amp enable GPIO
if [ -c /dev/i2c-0 ] && command -v i2ctransfer >/dev/null 2>&1; then
    i2ctransfer -f -y 0 w3@0x2c 0x01 0x53 0x00 >/dev/null 2>&1
    i2ctransfer -f -y 0 w3@0x2c 0xc1 0x01 0x80 >/dev/null 2>&1
fi

sleep 0.2

# 7. Wait up to 5s for card 0 (chtrt5677)
READY=0
i=0
while [ "$i" -lt 25 ]; do
    if grep -q "chtrt5677" /proc/asound/cards 2>/dev/null && [ -c /dev/snd/controlC0 ]; then
        READY=1
        break
    fi
    i=$((i + 1))
    sleep 0.2
done

if [ "$READY" -ne 1 ]; then
    log_kmsg "ERROR: chtrt5677 sound card did not become ready in time"
    exit 1
fi

# 8. Unmute all playback stages (SST DSP + RT5677)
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

log_kmsg "Audio hardware successfully configured!"
exit 0
