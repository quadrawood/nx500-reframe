#!/bin/sh
# Adapted from NX LUT Lite 0.4.1 (AGPL-3.0-only), album commands only.
set -eu
umask 077
D=/usr/lib/nx500-gallery
BIN=$D/bin/nxl-wifi-server
RADIO=$D/bin/nxl-wifi-radio
TMP=/tmp/nx500-gallery

# Log only fixed phase names and machine-readable result tokens. Raw status
# carries Wi-Fi credentials and is used solely by the local QR window.
report_failure() {
    printf 'ALBUM_RESULT stage=%s reason=%s\n' "$1" "$2" >&2
    if [ -n "${result_file:-}" ]; then
        printf 'ALBUM_RESULT stage=%s reason=%s\n' "$1" "$2" > "$result_file"
    fi
    exit 1
}

start_hotspot() {
    if ! current=$("$BIN" "$1"); then
        reason=$(printf '%s\n' "$current" | awk -F= '$1=="reason" && $2 ~ /^[A-Z0-9_]+$/ && length($2)<=64 {print $2;exit}')
        report_failure ap_start "${reason:-ALBUM_AP_FAILED}"
    fi
}

stop_album() {
    mode=$1
    native=$("$BIN" --stop) || native=$("$BIN" --stop) || :
    if [ "$mode" = hotspot ]; then
        "$RADIO" --stop >/dev/null || return 1
    else
        "$RADIO" --stock-album-ready || return 1
    fi
    final=$("$BIN" --status) || return 1
    printf '%s\n' "$final"
    printf '%s\n' "$final" | grep -Fxq 'ap_state=0'
}

case "${1:-}" in
  status) exec "$BIN" --status ;;
  stop)
    case "${2:-}" in hotspot|hotspot24) stop_album "$2" ;; *) exit 1 ;; esac
    exit $? ;;
  hotspot|hotspot24) mode=$1 ;;
  *) exit 1 ;;
esac

[ -d /mnt/mmc/DCIM ] || exit 1
# If this transaction exits midway, return the native hotspot and driver first.
result_file=
server_log=
armed=
publish_result() {
    [ -z "$server_log" ] || rm -f "$server_log"
    [ -z "$result_file" ] || mv -f "$result_file" "$TMP/wifi-last-result"
}
trap 'publish_result || :; if [ "$armed" ]; then stop_album "$mode" >/dev/null 2>&1 || :; fi' EXIT
trap 'exit 1' INT TERM HUP
[ -d "$TMP" ] && [ ! -L "$TMP" ] || report_failure preflight ALBUM_STATE_DIR_UNAVAILABLE
result_file=$(mktemp "$TMP/album-result.XXXXXX")
printf 'ALBUM_RESULT stage=start reason=ALBUM_INTERRUPTED\n' > "$result_file"
if [ "$mode" = hotspot24 ]; then
    "$RADIO" --stock-album-ready || report_failure preflight ALBUM_STOCK_NOT_READY
    "$BIN" --web-stop >/dev/null || report_failure preflight ALBUM_WEB_STOP_FAILED
    armed=yes
    start_hotspot --hotspot-start-24
else
    if ! migration=$("$D/bin/nxl-region-cn" --apply); then
        reason=$(printf '%s\n' "$migration" | awk '/^REGION_[A-Z0-9_]+$/ && length($0)<=64 {print;exit}')
        report_failure region "${reason:-REGION_APPLY_FAILED}"
    fi
    "$BIN" --web-stop >/dev/null || report_failure preflight ALBUM_WEB_STOP_FAILED
    armed=yes
    "$RADIO" --prepare >/dev/null || report_failure preflight ALBUM_RADIO_PREPARE_FAILED
    start_hotspot --hotspot-start
    "$RADIO" --confirm-profile >/dev/null || report_failure verify ALBUM_RADIO_PROFILE_FAILED
fi

# Upstream reads current status after the AP command finishes. The driver's
# asynchronous state/credential transition can straddle that command's output.
failure=ALBUM_AP_NOT_CONNECTED
for attempt in 1 2 3 4 5 6 7 8 9 10; do
    current=$("$BIN" --status) || report_failure verify ALBUM_STATUS_FAILED
    if printf '%s\n' "$current" | grep -Fxq 'connected=1'; then
        failure=ALBUM_AP_NOT_OWNED
        if printf '%s\n' "$current" | grep -Fxq 'owned=1'; then
            if printf '%s\n' "$current" | grep -Fxq 'security=wpa2'; then
                failure=
                break
            fi
            failure=ALBUM_WPA2_REQUIRED
        fi
    fi
    sleep 0.2
done
[ -z "$failure" ] || report_failure verify "$failure"
server_log=$(mktemp "$TMP/album-server.XXXXXX")
"$BIN" --serve "$D/wireless/web" </dev/null >/dev/null 2>"$server_log" &
server=$!
for tick in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do
    current=$("$BIN" --status) || break
    if printf '%s\n' "$current" | grep -Fxq 'running=1'; then
        trap - EXIT INT TERM HUP
        printf 'ALBUM_RESULT stage=web reason=ALBUM_READY\n' > "$result_file"
        publish_result || :
        printf '%s\n' "$current"
        exit 0
    fi
    kill -0 "$server" 2>/dev/null || break
    sleep 0.1
done
reason=$(awk '/^WIFI_RESULT reason=[A-Z0-9_]+ exit=[0-9]+$/ && length($2)<=71 {sub(/^reason=/,"",$2);print $2;exit}' "$server_log")
report_failure web "ALBUM_WEB_FAILED_${reason:-NOT_READY}"
