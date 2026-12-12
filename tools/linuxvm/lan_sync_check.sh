#!/bin/bash
# lan_sync_check.sh <server vm> <client vm> <app dir> - two we_manager copies on the 10.77.0.x LAN segment (the
# second NIC from qemu-extra). The server gets a playlist and serves it, the client connects by address, the playlist
# arrives on the client, and a start on the server shows up on both. Prints one PASS|FAIL line per check.
HERE=$(cd "$(dirname "$0")" && pwd)
server=${1:?usage: $0 <server vm> <client vm> <app dir>}
client=${2:?usage: $0 <server vm> <client vm> <app dir>}
app=${3:?usage: $0 <server vm> <client vm> <app dir>}
ITEMS=(1078208425 1111948150)
SERVER_ADDR=10.77.0.1
PORT=47820
status=0
vm=
pass() { echo "PASS $1"; }
fail() { echo "FAIL $1"; status=1; }
sshv() { "$HERE/linuxvm.sh" ssh "$vm" "$@" </dev/null; }
. "$HERE/wem_lib.sh"

setup() {
    vm=$1
    sshv 'pkill -x we-manager; true'
    wem_install || return 1
    wem_steam_lib "${ITEMS[@]}"
    wem_run || return 1
    cdp "window.electronAPI.library.scan()" >/dev/null
    sleep 5
}

setup "$server" || { echo "FAIL setup $server"; exit 1; }
setup "$client" || { echo "FAIL setup $client"; exit 1; }

vm=$server
ids=$(printf "'%s'," "${ITEMS[@]}")
out=$(cdp "window.electronAPI.playlist.create('lan check').then(p => window.electronAPI.playlist.addItems(p.id, [${ids%,}]).then(() => p.id))")
playlist=$(echo "$out" | tr -d '"' | tail -1)
[ -n "$playlist" ] && pass "playlist on the server: $playlist" || fail "playlist create: $out"

cdp "window.electronAPI.lanSync.set({ role: 'server', port: $PORT, name: 'server' })" >/dev/null
vm=$client
cdp "window.electronAPI.lanSync.set({ role: 'client', serverAddress: '$SERVER_ADDR', serverPort: $PORT })" >/dev/null

for _ in $(seq 20); do
    out=$(cdp "window.electronAPI.lanSync.get().then(r => JSON.stringify(r.status))")
    echo "$out" | grep -q 'state[^,]*connected' && break
    sleep 2
done
echo "$out" | grep -q 'state[^,]*connected' && pass "client connected: $out" || fail "client not connected: $out"

out=$(cdp "window.electronAPI.playlist.getAll().then(list => JSON.stringify(list.map(p => p.title)))")
echo "$out" | grep -q "lan check" && pass "playlist arrived on the client" || fail "playlist not on the client: $out"

vm=$server
cdp "window.electronAPI.playlist.start('$playlist')" >/dev/null
sleep 20
vm=$client
out=$(cdp "window.electronAPI.playlist.getState().then(s => JSON.stringify(s))")
echo "client playback: $out" | cut -c1-300
[ -n "$playlist" ] && echo "$out" | grep -qF "$playlist" && pass "client follows the server's playlist" || fail "client not following: $out"

# the VMs are reused: a client left pointing at the server would follow it in the next check
for vm in "$client" "$server"; do
    cdp "window.electronAPI.lanSync.set({ role: 'off' }).then(() => window.electronAPI.playlist.stop()).then(() => window.electronAPI.playlist.getAll()).then(list => Promise.all(list.filter(p => p.title === 'lan check').map(p => window.electronAPI.playlist.delete(p.id))))" >/dev/null
done

exit $status
