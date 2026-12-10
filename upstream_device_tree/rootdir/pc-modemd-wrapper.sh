#!/system/bin/sh
# pc-modemd-wrapper.sh - Wrapper for pc-modemd to handle route configuration
# This ensures routes are set up after MBIM connection

exec /vendor/bin/pc-modemd
