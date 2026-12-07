#!/system/bin/sh
# Tablets and PCs with a detachable keyboard: Android hides the on-screen keyboard while it sees a physical one,
# and their firmware reports the built-in keyboard (i8042) with none attached. "Show on-screen keyboard" (Settings >
# System > Keyboard) starts on for them, once per person; whoever turns it off keeps it off.
CHASSIS=$(cat /sys/class/dmi/id/chassis_type 2>/dev/null)
case "$CHASSIS" in
    # SMBIOS: 30 tablet, 32 detachable
    30|32) ;;
    *) exit 0 ;;
esac
for dir in /data/system/users/*/; do
    user=$(basename "$dir")
    case "$user" in
        ''|*[!0-9]*) continue ;;
    esac
    [ "$(settings --user "$user" get secure pc_ime_on_tablet)" = null ] || continue
    settings --user "$user" put secure show_ime_with_hard_keyboard 1
    settings --user "$user" put secure pc_ime_on_tablet 1
done
