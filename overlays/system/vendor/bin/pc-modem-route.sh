#!/system/bin/sh
# pc-modem-route.sh - Configure routes for MBIM modem
# This sets up routing for wwan0 interface

IFACE="$1"
GATEWAY="$2"

# Add default route for the modem interface
ip route add default via "$GATEWAY" dev "$IFACE" table main || true

# Add routing for DNS if needed
# This ensures traffic can reach the internet through the modem
