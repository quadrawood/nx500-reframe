#!/bin/sh
# Samsung NX500 1.12 stock APP preference backup.
# Run as root on an idle camera, with the SD card mounted at /mnt/mmc.
#   sh /mnt/mmc/nx500-menu-config.sh save
#   sh /mnt/mmc/nx500-menu-config.sh check
#   sh /mnt/mmc/nx500-menu-config.sh restore
# Use the same NX500 body and a compatible APP preference layout.
# The APP image can include personal preferences. Keep the backup private.
set -eu
umask 077
export LC_ALL=C
PATH=/usr/bin:/bin:/usr/sbin:/sbin
export PATH

card=/mnt/mmc
prefman=/usr/bin/prefman
archive=$card/NX500-menu-config.tar
rollback=$card/.NX500-menu-config.rollback
action=${1:-help}
work=
pending=

fail() {
    printf 'ERROR: %s\n' "$*" >&2
    exit 1
}

cleanup() {
    if [ -n "$pending" ]; then rm -f "$pending"; fi
    if [ -n "$work" ]; then
        cd /
        rm -f "$work"/app.bin "$work"/schema "$work"/checksums \
              "$work"/app.current "$work"/current.schema "$work"/app.verify "$work"/sysrw
        rmdir "$work"
    fi
}
trap cleanup 0
trap 'exit 1' HUP INT TERM

snapshot_app() {
    "$prefman" save_file 0 "$1" >&2 && [ -s "$1" ]
}

apply_app() {
    "$prefman" load_file 0 "$1" &&
        rm -f "$work/app.verify" &&
        snapshot_app "$work/app.verify" &&
        [ "$(md5sum < "$1")" = "$(md5sum < "$work/app.verify")" ] &&
        "$prefman" save 0
}

case "$action" in
    save|check|restore) [ "$#" -eq 1 ] || fail 'Expected one command.' ;;
    help|-h|--help)
        printf 'Usage: sh %s save|check|restore\n' "$0"
        exit 0 ;;
    *) fail 'Use save, check or restore.' ;;
esac

[ "$(id -u)" = 0 ] || fail 'Run from a root shell on the camera.'
# The factory SD launcher uses /mnt/mmc even when it is a symlink or alias.
card_path=$(CDPATH= cd -P "$card" 2>/dev/null && pwd -P) ||
    fail 'Cannot open the SD card at /mnt/mmc.'
card_device=$(stat -c %d "$card_path") ||
    fail 'Cannot identify the SD card filesystem.'
root_device=$(stat -c %d /) || fail 'Cannot identify the system filesystem.'
usr_device=$(stat -c %d /opt/usr) || fail 'Cannot identify internal user storage.'
printf 'CARD_PATH=%s CARD_DEVICE=%s\n' "$card_path" "$card_device"
[ "$card_device" != "$root_device" ] && [ "$card_device" != "$usr_device" ] ||
    fail 'The SD card path points to internal storage.'
[ -x "$prefman" ] || fail 'Camera preference storage unavailable.'
work=$(mktemp -d /tmp/nx500-menu-config.XXXXXX) || fail 'Cannot create work directory.'
cd "$work"

"$prefman" info 3 > sysrw || fail 'Cannot identify preference layout.'
grep -q SYSRWPREF_SHUTTER_COUNT sysrw || fail 'Expected NX500 SYSRW layout.'
"$prefman" info 0 | awk '/APPPREF_/ && $1 ~ /^0x[0-9a-fA-F]+$/ {print $1,$2,$3}' > current.schema
grep -q ' APPPREF_LANGUAGE$' current.schema || fail 'Cannot read APP layout.'

# Count directory entries, not pathname lookups: damaged exFAT directories
# can have several entries for one name, and open() would pick just one.
entries=$(ls -1A "$card") || fail 'Could not list the SD card root.'
counts=$(printf '%s\n' "$entries" | awk '
    tolower($0)=="nx500-menu-config.tar" {++target}
    tolower($0)==".nx500-menu-config.rollback" {++previous}
    END {print target+0, previous+0}')
read -r target_count previous_count <<EOF
$counts
EOF
[ "$target_count" -le 1 ] && [ "$previous_count" -le 1 ] ||
    fail 'Duplicate backup names on SD. Put one recovered archive on a clean card.'
for file in "$archive" "$rollback"; do
    [ ! -L "$file" ] && { [ ! -e "$file" ] || [ -f "$file" ]; } ||
        fail 'A backup path is not a regular file.'
done

extract_backup() {
    [ -f "$1" ] || return 1
    # Extract only these members to private, locally chosen filenames.
    for member in app.bin schema checksums; do
        tar -xOf "$1" "$member" > "$member" || return 1
    done
    expected=$(md5sum app.bin schema) || return 1
    stored=$(cat checksums) || return 1
    [ -s app.bin ] && [ "$expected" = "$stored" ] &&
        [ "$(md5sum < schema)" = "$(md5sum < current.schema)" ]
}

if [ "$action" = save ]; then
    if [ -f "$rollback" ]; then
        if extract_backup "$archive"; then
            rm -f "$rollback"
        elif [ ! -e "$archive" ] && extract_backup "$rollback"; then
            mv "$rollback" "$archive"
        else
            fail 'An interrupted save needs recovery. Try check before saving again.'
        fi
        rm -f app.bin schema checksums
    fi

    snapshot_app "$work/app.bin" || fail 'Could not export APP preferences.'
    cp current.schema schema
    md5sum app.bin schema > checksums
    pending=$(mktemp "$card/.nx500-menu-config.XXXXXX") || fail 'SD card is not writable.'
    tar -cf "$pending" app.bin schema checksums
    tar -df "$pending"
    if [ -f "$archive" ]; then
        # Tizen exFAT can leave duplicate directory entries when rename replaces
        # an existing name. Both destinations below must be absent beforehand.
        [ ! -e "$rollback" ] || fail 'Rollback path already exists.'
        mv "$archive" "$rollback" || fail 'Could not move the previous backup aside.'
    fi
    sync
    if [ -e "$archive" ]; then
        fail 'Backup name still exists after being moved. The previous copy was retained.'
    fi
    if ! mv "$pending" "$archive"; then
        if [ -f "$rollback" ] && [ ! -e "$archive" ]; then
            mv "$rollback" "$archive" || :
        fi
        fail 'Could not publish the new backup.'
    fi
    pending=
    sync
    rm -f "$rollback"
    sync
    printf 'SAVE_OK %s\n' "$archive"
    exit 0
fi

if extract_backup "$archive"; then
    chosen=$archive
elif extract_backup "$rollback"; then
    chosen=$rollback
else
    fail 'No valid APP backup for this camera layout.'
fi
printf 'BACKUP_OK %s\n' "$chosen"
[ "$action" = restore ] || exit 0

snapshot_app "$work/app.current" || fail 'Could not snapshot current APP.'
[ "$(wc -c < app.current)" -eq "$(wc -c < app.bin)" ] || fail 'APP image size differs.'
if apply_app "$work/app.bin"; then
    sync
    printf 'RESTORE_OK. Power off normally, then turn the camera on.\n'
    exit 0
fi

printf 'Restore failed, attempting to restore previous settings.\n' >&2
recovered=1
apply_app "$work/app.current" || recovered=0
sync
[ "$recovered" = 1 ] || fail 'Rollback failed. Keep the SD backup and retry after resolving the reported error.'
fail 'Previous settings restored.'
