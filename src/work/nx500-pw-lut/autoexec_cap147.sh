#!/bin/sh
card=/mnt/mmc
export LC_ALL=C
umask 077
[ ! -e "$card/nx500.bin" ] && [ ! -e "$card/NX500.bin" ] || exit 1
[ -f "$card/nx500_cap147.arm" ] && [ -f "$card/info.tg" ] && [ -f "$card/nx_cs.adj" ] || exit 1
if [ "${1:-}" != --observe ]; then
    /bin/sh "$card/autoexec.sh" --observe </dev/null >/dev/null 2>&1 &
    exit 0
fi
dir="$card/NX500_147_FIRSTLOOK"
mkdir -p "$dir" || exit 1
tmp=$(mktemp -d /tmp/nx500-cap147.XXXXXX) || exit 1
trap 'rm -f "$tmp/observer"; rmdir "$tmp"' 0
log="$dir/$(date +%Y%m%d_%H%M%S)_$$.txt"
set -C
{
    printf 'BOOTMODE=%s\nBOOT_ID=%s\n' "$(cat /sys/power/bootmode 2>/dev/null)" \
        "$(cat /proc/sys/kernel/random/boot_id)"
    app=/usr/apps/com.samsung.di-camera-app/bin/di-camera-app
    pid=
    count=0
    while [ -z "$pid" ] && [ "$count" -lt 8 ]; do
        for candidate in /proc/[0-9]*; do
            [ "$(readlink "$candidate/exe" 2>/dev/null)" = "$app" ] || continue
            pid=${candidate##*/}
            break
        done
        if [ -z "$pid" ]; then sleep 1; fi
        count=$((count+1))
    done
    if [ -n "$pid" ]; then
        printf 'APP_PID=%s\n' "$pid"
        cat "/proc/$pid/maps" > "${log%.txt}_maps.txt"
    else
        printf 'APP_MAPS_UNAVAILABLE\n'
    fi
    cp "$card/nx500_cap147.arm" "$tmp/observer" && chmod 700 "$tmp/observer" || exit 1
    "$tmp/observer"
} > "$log" 2>&1
sync
