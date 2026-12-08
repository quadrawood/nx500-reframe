#!/bin/sh
# SD-triggered rollback for the persistent CN edition.
set -eu
card=/mnt/mmc
[ -f "$card/nx500_restore_dk.tag" ] || exit 0
{
    case "$(cat /sys/power/bootmode)" in 2|3) ;; *) echo REGION_BOOTMODE_UNSUPPORTED; exit 1 ;; esac
    [ "$(cat /sys/class/extcon/USB/state)" = 0 ] || { echo REGION_USB_CONNECTED; exit 1; }
    [ ! -e /opt/etc/.hib_capturing ] || { echo REGION_HIB_CAPTURE_ACTIVE; exit 1; }
    awk '$1=="/dev/mmcblk0p9"{busy=1} END{exit busy+0}' /proc/swaps ||
        { echo REGION_HIB_SWAP_ACTIVE; exit 1; }
    /usr/lib/nx500-gallery/bin/nxl-region-cn --restore
} > "$card/NX500_RESTORE_DK.txt" 2>&1
