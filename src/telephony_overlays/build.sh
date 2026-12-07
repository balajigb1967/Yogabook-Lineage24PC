#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/../.." && pwd)"
OUT_OVERLAY_DIR="$ROOT_DIR/overlays/system/product/overlay"

AAPT2="${AAPT2:-/tmp/tele_check/aapt2}"
FRAMEWORK_APK="${FRAMEWORK_APK:-/tmp/tele_check/framework-res.apk}"
SETTINGS_APK="${SETTINGS_APK:-/tmp/tele_check/Settings.apk}"

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

# Generate deterministic local signing key if missing
KEY_PEM="$SCRIPT_DIR/rro_key.pem"
CERT_DER="$SCRIPT_DIR/rro_cert.der"
if [ ! -f "$KEY_PEM" ] || [ ! -f "$CERT_DER" ]; then
    openssl genrsa -out "$KEY_PEM" 2048 2>/dev/null
    openssl req -new -x509 -key "$KEY_PEM" -outform DER -out "$CERT_DER" \
        -days 10000 -subj "/CN=YogaBook Lineage PC Telephony RRO" 2>/dev/null
fi

build_rro() {
    local name="$1"
    local src_dir="$SCRIPT_DIR/$name"
    local import_args="$2"
    local out_apk="$3"

    mkdir -p "$TMP_DIR/$name/compiled"
    "$AAPT2" compile --dir "$src_dir/res" -o "$TMP_DIR/$name/compiled.zip"
    # shellcheck disable=SC2086
    "$AAPT2" link \
        --manifest "$src_dir/AndroidManifest.xml" \
        $import_args \
        --auto-add-overlay \
        --min-sdk-version 37 \
        --target-sdk-version 37 \
        -o "$TMP_DIR/$name/unsigned.apk" \
        "$TMP_DIR/$name/compiled.zip"
    python3 "$SCRIPT_DIR/sign_apk_v2.py" "$TMP_DIR/$name/unsigned.apk" "$out_apk" "$KEY_PEM" "$CERT_DER"
}

mkdir -p "$OUT_OVERLAY_DIR"
build_rro "framework" "-I $FRAMEWORK_APK" "$OUT_OVERLAY_DIR/PcTelephonyFrameworkOverlay.apk"
build_rro "settings" "-I $FRAMEWORK_APK -I $SETTINGS_APK" "$OUT_OVERLAY_DIR/PcTelephonySettingsOverlay.apk"

ls -lh "$OUT_OVERLAY_DIR"/PcTelephony*Overlay.apk
