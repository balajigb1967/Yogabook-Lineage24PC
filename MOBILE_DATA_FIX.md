# Fix for YogaBook Mobile Data (BSNL/CellOne) - Summary

## Problem
The Intel XMM7260 modem on YogaBook YB1-91L has two services competing for `/dev/cdc-wdm0`:
1. **pc-modemd** - MBIM data connection (IP, DNS, gateway, routes)
2. **vendor.radio-xmm7260** - SIM, network registration, RIL

Both try to access the MBIM channel simultaneously, causing timeouts.

## Solution Files Created/Modified

### 1. `/home/balaji/yogabook-lineage-pc/upstream_device_tree/rootdir/pc-modemd.rc` (NEW)
- Sets pc-modemd as `disabled` initially
- Starts pc-modemd only AFTER radio HAL has SIM loaded and network registered:
  ```rc
  on property:gsm.sim.state=LOADED && property:init.svc.vendor.radio-xmm7260=running
      start pc-modemd
  ```
- Adds route configuration when modem connects:
  ```rc
  on property:vendor.pc.modem.state=connected
      exec - root root -- /system/bin/sh /vendor/bin/pc-modem-route.sh wwan0 100.83.196.1
  ```

### 2. `/home/balaji/yogabook-lineage-pc/upstream_device_tree/rootdir/pc-modem-route.sh` (NEW)
- Configures default route for mobile data
- Sets up gateway and subnet routes for wwan0
- Called automatically when `vendor.pc.modem.state=connected`

### 3. `/home/balaji/yogabook-lineage-pc/upstream_device_tree/rootdir/init.pc.rc` (MODIFIED)
- Added import for pc-modemd.rc

### 4. `/home/balaji/yogabook-lineage-pc/upstream_device_tree/device.mk` (MODIFIED)
- Added pc-modemd.rc to PRODUCT_COPY_FILES
- Added pc-modem-route.sh to PRODUCT_COPY_FILES

## How It Works

1. **Boot**: Both services start in `late_start` class, but pc-modemd is `disabled`
2. **Radio HAL starts**: `vendor.radio-xmm7260` (class main) registers SIM
3. **SIM loads**: `gsm.sim.state` becomes `LOADED`
4. **pc-modemd starts**: Triggered by both SIM loaded AND radio HAL running
5. **Modem connects**: `vendor.pc.modem.state` becomes `connected`
6. **Routes configured**: pc-modem-route.sh runs, sets up default gateway

## Manual Test (Already Verified Working)

```bash
# 1. Stop pc-modemd to let radio HAL register
adb shell stop pc-modemd

# 2. Fix device permissions (needs root)
adb root
adb shell chmod 666 /dev/cdc-wdm0

# 3. Restart radio HAL - SIM loads, network registers
adb shell setprop ctl.restart vendor.radio-xmm7260
# Wait for: gsm.sim.state=LOADED, service shows IN_SERVICE

# 4. Start pc-modemd to bring up data connection
adb shell start pc-modemd
# Wait for: vendor.pc.modem.state=connected

# 5. Add default route
adb shell ip route add default via 100.83.196.1 dev wwan0
```

## Build Instructions

```bash
cd /home/balaji/yogabook-lineage-pc
./build_yogabook_pc_iso.sh
```

The fix ensures proper sequencing: Radio HAL registers SIM/network FIRST, then pc-modemd establishes data connection, then routes are auto-configured.