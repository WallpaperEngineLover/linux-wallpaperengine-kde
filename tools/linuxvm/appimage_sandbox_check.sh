#!/bin/bash
# appimage_sandbox_check.sh <vm> <WE-Manager.AppImage> <on|off> - starts we_manager's AppImage in the VM's desktop session
# and looks at Chromium's sandbox: `on` expects no --no-sandbox on any process and every renderer under seccomp (the
# distribution lets unprivileged user namespaces through, AppRun's `unshare -Ur true` probe passes); `off` expects the flag
# on every process (Ubuntu 24.04's AppArmor refuses the uid map, the probe fails and AppRun adds the flag) and the app still
# up. Then the app writes its autostart entry (DevTools, like wem_check.sh), the VM reboots and the same checks run on what
# the session started at login. NO_AUTOSTART=1 skips that part.
# Needs the VM running and its session logged in (sessenv). Prints one PASS|FAIL line per check, leaves nothing running.
HERE=$(cd "$(dirname "$0")" && pwd)
vm=$1 appimage=$2 expect=$3
[ -n "$vm" ] && [ -f "$appimage" ] && { [ "$expect" = on ] || [ "$expect" = off ]; } \
    || { echo "usage: $0 <vm> <WE-Manager.AppImage> <on|off>" >&2; exit 2; }
sshv() { "$HERE/linuxvm.sh" ssh "$vm" "$@" </dev/null; }
status=0
pass() { echo "PASS $1"; }
fail() { echo "FAIL $1"; status=1; }
name=$(basename "$appimage")

inspect() {
    sshv "$(cat <<'EOF'
main=
for p in $(pgrep -u "$(id -u)" -x we-manager); do
    tr '\0' ' ' < /proc/$p/cmdline | grep -q -- '--type=' || { main=$p; break; }
done
[ -n "$main" ] || { echo "main=none"; exit 0; }
total=0; flagged=0; sandboxed=0; renderers=0
for p in $(pgrep -u "$(id -u)" -x we-manager); do
    total=$((total + 1))
    tr '\0' ' ' < /proc/$p/cmdline | grep -q -- '--no-sandbox' && flagged=$((flagged + 1))
    if tr '\0' ' ' < /proc/$p/cmdline | grep -q -- '--type=renderer'; then
        renderers=$((renderers + 1))
        [ "$(sed -n 's/^Seccomp:[[:space:]]*//p' /proc/$p/status)" = 2 ] && sandboxed=$((sandboxed + 1))
    fi
done
echo "main=$main processes=$total flagged=$flagged renderers=$renderers seccomp_renderers=$sandboxed"
EOF
)"
}

check() {
    local label=$1 report processes flagged renderers seccomp
    report=$(inspect)
    echo "     $label: $report"
    processes=$(echo "$report" | sed -n 's/.* processes=\([0-9]*\) .*/\1/p')
    flagged=$(echo "$report" | sed -n 's/.* flagged=\([0-9]*\) .*/\1/p')
    renderers=$(echo "$report" | sed -n 's/.* renderers=\([0-9]*\) .*/\1/p')
    seccomp=$(echo "$report" | sed -n 's/.*seccomp_renderers=\([0-9]*\).*/\1/p')
    if [ -z "$processes" ]; then
        fail "$label: $name did not start"
        return
    fi
    pass "$label: started ($processes processes, $renderers renderers)"
    if [ "$renderers" -gt 0 ]; then pass "$label: a renderer exists"; else fail "$label: no renderer process"; fi
    if [ "$expect" = on ]; then
        [ "$flagged" = 0 ] && pass "$label: no process runs with --no-sandbox" || fail "$label: $flagged processes run with --no-sandbox"
        [ "$renderers" -gt 0 ] && [ "$seccomp" = "$renderers" ] && pass "$label: all $renderers renderers are under seccomp" \
            || fail "$label: renderers under seccomp: $seccomp of $renderers"
    else
        [ "$flagged" = "$processes" ] && pass "$label: every process runs with --no-sandbox" \
            || fail "$label: $flagged of $processes processes run with --no-sandbox"
    fi
}

stop_app() {
    sshv 'pkill -x we-manager; sleep 3; pgrep -x we-manager >/dev/null && pkill -9 -x we-manager; true'
    local left
    left=$(sshv 'pgrep -c -x we-manager; true')
    [ "$left" = 0 ] && pass "nothing left running" || fail "$left we-manager processes left"
}

sshv 'mkdir -p ~/wem-test ~/wem ~/lwe; pkill -x we-manager 2>/dev/null; rm -f ~/.config/autostart/we-manager.desktop; true'
"$HERE/linuxvm.sh" scp "$vm" "$appimage" "wem-test/$name" || exit 1
"$HERE/linuxvm.sh" scp "$vm" "$HERE/sessenv.sh" lwe/sessenv.sh || exit 1
"$HERE/linuxvm.sh" scp "$vm" "$HERE/cdp.py" wem/cdp.py || exit 1
sshv "chmod +x ~/wem-test/$name; bash ~/lwe/sessenv.sh >/dev/null" || exit 1

echo "     user namespace probe in the guest: $(sshv 'unshare -Ur true 2>&1 && echo ok || echo blocked' | tr '\n' ' ')"

sshv ". ~/sessenv; rm -f ~/wem-test/app.log; (setsid nohup ~/wem-test/$name --remote-debugging-port=9222 > ~/wem-test/app.log 2>&1 </dev/null &); sleep 25"
check "started by hand"
sshv 'tail -n 3 ~/wem-test/app.log | cut -c1-200' | sed 's/^/     log: /'

if [ -z "$NO_AUTOSTART" ]; then
    sshv ". ~/sessenv; cd ~/wem; timeout 60 python3 cdp.py 'window.electronAPI.config.setAutostart(true, false, null)' 2>&1 | cut -c1-300" | sed 's/^/     cdp: /'
    entry=$(sshv 'grep "^Exec=" ~/.config/autostart/we-manager.desktop 2>/dev/null')
    if [ -z "$entry" ]; then
        fail "no autostart entry was written"
    else
        echo "     autostart entry: $entry"
        case $entry in *--no-sandbox*) fail "the autostart entry carries --no-sandbox" ;; *) pass "the autostart entry has no --no-sandbox" ;; esac
        stop_app
        sshv 'sync; sudo systemctl reboot' >/dev/null 2>&1
        sleep 20
        up=0
        for _ in $(seq 90); do
            sshv 'true' 2>/dev/null && sshv 'bash ~/lwe/sessenv.sh' >/dev/null 2>&1 && { up=1; break; }
            sleep 4
        done
        if [ $up = 1 ]; then
            pass "the VM is back with its desktop session"
            for _ in $(seq 40); do
                [ "$(sshv 'pgrep -c -x we-manager; true')" -gt 0 ] && break
                sleep 3
            done
            sleep 15
            check "autostarted at login"
        else
            fail "no desktop session after the reboot"
        fi
    fi
fi

sshv 'rm -f ~/.config/autostart/we-manager.desktop; true'
stop_app
exit $status
