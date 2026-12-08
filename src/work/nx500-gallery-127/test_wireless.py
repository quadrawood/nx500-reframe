"""Run the production band selection and cleanup script against owned-AP fixtures."""
import subprocess
from tempfile import TemporaryDirectory
from pathlib import Path

from build_app import HERE, replace_once


SHELL=Path('C:/Program Files/Git/bin/sh.exe')
FIXTURE=r'''
server() {
    printf 'server %s\n' "$1" >> "$TRACE"
    case "$1" in
    --hotspot-start|--hotspot-start-24)
        if [ -n "$AP_FAILURE" ]; then
            printf 'reason=%s\npassword_hex=534543524554\n' "$AP_FAILURE"
            return 1
        fi
        printf 'connected=0\n' ;;
    --status)
        if grep -Fq -- 'server --stop' "$TRACE"; then printf 'ap_state=0\n';
        elif grep -Fq -- 'server --serve' "$TRACE"; then printf 'running=1\n';
        elif [ "$DELAY" = 1 ] && [ "$(grep -c 'server --status' "$TRACE")" -eq 1 ]; then
            printf 'connected=0\n';
        else printf 'connected=1\nowned=1\nsecurity=%s\n' "$SECURITY"; fi ;;
    --serve) sleep 0.2 ;;
    esac
}
radio() { printf 'radio %s\n' "$1" >> "$TRACE"; }
migrate() { printf 'migrate %s\n' "$1" >> "$TRACE"; printf '%s\n' "$REGION"; [ "$REGION" != REGION_WIFI_BUSY ]; }
'''


def replay(band,region,security,expected,success,reason='',ap_failure='',delay=0):
    script=(HERE/'wifi.sh').read_text(encoding='ascii')
    script=replace_once(script,'BIN=$D/bin/nxl-wifi-server\nRADIO=$D/bin/nxl-wifi-radio',FIXTURE+'\nBIN=server\nRADIO=radio')
    script=replace_once(script,'[ -d /mnt/mmc/DCIM ] || exit 1',':')
    script=replace_once(script,'"$D/bin/nxl-region-cn" --apply','migrate --apply')
    with TemporaryDirectory(prefix='nx500-wireless-test-') as sandbox:
        log=Path(sandbox)/'trace.log'
        path='/' + log.drive[0].lower()+log.as_posix()[2:]
        script=replace_once(script,'TMP=/tmp/nx500-gallery','TMP="${TRACE%/*}"')
        settings=f"TRACE='{path}'\nREGION='{region}'\nSECURITY='{security}'\nAP_FAILURE='{ap_failure}'\nDELAY={delay}\n"
        result=subprocess.run([SHELL,'-s','--',band],input=settings+script,text=True,capture_output=True)
        assert (result.returncode==0)==success,result
        events=log.read_text().splitlines() if log.exists() else []
        assert events[:len(expected)]==expected,events
        assert ('server --serve' in events)==success,events
        assert reason in result.stderr and '534543524554' not in result.stderr,result
        if reason:
            recorded=(log.parent/'wifi-last-result').read_text()
            assert reason in recorded and '534543524554' not in recorded,recorded


if __name__=='__main__':
    low=['radio --stock-album-ready','server --web-stop','server --hotspot-start-24']
    high=['migrate --apply','server --web-stop','radio --prepare','server --hotspot-start','radio --confirm-profile']
    status='server --status'
    replay('hotspot24','DK','wpa2',low+[status,status],True,delay=1)
    replay('hotspot','REGION_APPLIED_CN','wpa2',high+[status],True)
    replay('hotspot','REGION_WIFI_BUSY','wpa2',['migrate --apply'],False,'REGION_WIFI_BUSY')
    cleanup24=['server --stop','radio --stock-album-ready','server --status']
    replay('hotspot24','CN','none',low+[status]*10+cleanup24,False,'ALBUM_WPA2_REQUIRED')
    reason='HOTSPOT_STOCK_24_UNCONFIRMED'
    replay('hotspot24','DK','wpa2',low+cleanup24,False,reason,reason)
    print('PASS upstream order, delayed native readiness, persistent CN gating, no open-AP server, owned cleanup')
