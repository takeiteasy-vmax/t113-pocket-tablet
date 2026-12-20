#!/bin/sh
set -eu

# Set these for the actual LCD and touch event node. The SDK provides linuxfb.
export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-linuxfb:fb=/dev/fb0}"
export QT_QPA_FB_DRM="${QT_QPA_FB_DRM:-0}"
if [ -n "${POCKET_TOUCH_DEVICE:-}" ]; then
    export QT_QPA_EVDEV_TOUCHSCREEN_PARAMETERS="$POCKET_TOUCH_DEVICE"
fi
export QT_QPA_GENERIC_PLUGINS="${QT_QPA_GENERIC_PLUGINS:-evdevtouch}"

exec "${POCKET_BINARY:-/usr/bin/pocket-tablet}" --tina \
    --media-dir "${POCKET_MEDIA_DIR:-/mnt/UDISK}" \
    --wifi-socket "${POCKET_WIFI_SOCKET:-/var/sockets/wlan0}"
