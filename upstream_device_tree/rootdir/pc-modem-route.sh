#!/system/bin/sh
# pc-modem-route.sh - Configure default route for mobile data
# Called by pc-modemd after MBIM connection is established

IFACE=$1
GATEWAY=$2

if [ -z "$IFACE" ] || [ -z "$GATEWAY" ]; then
    echo "Usage: $0 <interface> <gateway>"
    exit 1
fi

# Add default route for mobile data
ip route replace default via "$GATEWAY" dev "$IFACE"

# Also add route for the subnet
ip route replace 100.83.0.0/16 dev "$IFACE"

echo "Route configured for $IFACE via $GATEWAY"
