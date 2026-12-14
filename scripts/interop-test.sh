#!/usr/bin/env bash
# End-to-end test: Rust server + C clients (PS5 and PC platform ids) over UDP.
#   1. standard server: two players see each other, menu flow
#   2. modded server: logo in the server list, example resources (scripts,
#      chat commands, events, teleport), file downloads with SHA-256 check
#   3. the same download through a proxy that loses 20 % of all packets
# Usage: scripts/interop-test.sh <ngm-server> <ngm-sim>
set -euo pipefail
SERVER="$1"; SIM="$2"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
LOG="$(mktemp -d)"
PIDS=()
# shellcheck disable=SC2329  # called via trap
cleanup() { for p in "${PIDS[@]}"; do kill "$p" 2>/dev/null || true; done; rm -rf "$LOG"; }
trap cleanup EXIT
rc=0
fail() { echo "FAIL: $*"; rc=1; }

# ------------------------------------------------------------ 1. standard
printf 'port = 27499\nname = "CI"\ndata_dir = "%s"\n' "$LOG/standard-data" > "$LOG/standard.toml"
"$SERVER" --config "$LOG/standard.toml" > "$LOG/standard.log" 2>&1 &
PIDS+=($!)
sleep 1
"$SIM" query "127.0.0.1:27499" | tee "$LOG/query.log"
grep -q "Kind:        Standard" "$LOG/query.log" || fail "standard server not shown as Standard"
"$SIM" join "127.0.0.1:27499" Lucia --platform ps5 --seconds 9 --expect 1 > "$LOG/a.log" 2>&1 & A=$!
"$SIM" join "localhost:27499" Jason --platform pc --seconds 9 --expect 1 > "$LOG/b.log" 2>&1 & B=$!
"$SIM" menu "127.0.0.1:27499" MenuTester > "$LOG/menu.log" 2>&1 & M=$!
wait "$A" || fail "Lucia"
wait "$B" || fail "Jason"
wait "$M" || fail "menu"
grep -q "Jason (PC)" "$LOG/a.log" || fail "Lucia did not see Jason"
grep -q "Lucia (PS5)" "$LOG/b.log" || fail "Jason did not see Lucia"
grep -q "MenuTester: Hello from the menu" "$LOG/a.log" || fail "chat from the menu did not arrive"
# accounts: every player got one; the menu created its account through the UI
grep -q "Account: Lucia (id" "$LOG/a.log" || fail "Lucia has no account"
grep -q "Account MenuTester created" "$LOG/menu.log" || fail "account screen in the menu"
"$SIM" join "127.0.0.1:27499" Lucia --seconds 2 --password wrong-password > "$LOG/wrongpw.log" 2>&1 && fail "wrong password accepted"
grep -q "Wrong password" "$LOG/wrongpw.log" || fail "wrong password not reported"

# ------------------------------------------------------------ 2. modded
mkdir -p "$LOG/modded"
cp -r "$ROOT/deploy/resources" "$LOG/modded/resources"
mkdir -p "$LOG/modded/resources/big/data"
head -c 1500000 /dev/urandom > "$LOG/modded/resources/big/data/blob.bin"
printf "files { 'data/*' }\n" > "$LOG/modded/resources/big/fxmanifest.lua"
printf '\x89PNG\r\n\x1a\n' > "$LOG/modded/logo.png"
head -c 5000 /dev/urandom >> "$LOG/modded/logo.png"
cat > "$LOG/modded/server.toml" <<TOML
mode = "modded"
port = 27498
admin_password = "ci-admin-pass"
data_dir = "data"
name = "CI Modded"
description = "Scripts and downloads"
logo = "logo.png"
[convars]
motd = "Welcome to CI"
TOML
"$SERVER" --config "$LOG/modded/server.toml" > "$LOG/modded.log" 2>&1 &
PIDS+=($!)
sleep 1
"$SIM" query "127.0.0.1:27498" --logo "$LOG/logo-got.png" | tee "$LOG/mquery.log"
grep -q "Kind:        Modded" "$LOG/mquery.log" || fail "modded server not shown as Modded"
grep -q "Downloads:   3 files" "$LOG/mquery.log" || fail "server list does not show the downloads"
cmp -s "$LOG/logo-got.png" "$LOG/modded/logo.png" || fail "logo differs"
"$SIM" join "127.0.0.1:27498" Lucia --platform ps5 --seconds 6 --expect 1 --cache "$LOG/cache-a" --expect-files 3 \
  --chat "/players" --chat "Hallo" --chat "/tp 1 2 3" --event assets-demo:hello "from CI" > "$LOG/ma.log" 2>&1 & A=$!
"$SIM" join "127.0.0.1:27498" Jason --platform pc --seconds 6 --expect 1 --cache "$LOG/cache-b" --expect-files 3 > "$LOG/mb.log" 2>&1 & B=$!
wait "$A" || fail "modded: Lucia"
wait "$B" || fail "modded: Jason"
grep -q "Welcome to CI" "$LOG/ma.log" || fail "playerJoining script did not run"
grep -q "Lucia, #. Jason\|Jason, #. Lucia" "$LOG/ma.log" || fail "/players command"
grep -q "\[chat\]    Lucia: Hallo" "$LOG/mb.log" || fail "chat did not reach Jason"
grep -q "\[teleport\] 1.0 2.0 3.0" "$LOG/ma.log" || fail "/tp did not teleport"
grep -q "assets-demo:spawn" "$LOG/ma.log" || fail "client event did not arrive"
grep -q "Lucia says: from CI" "$LOG/modded.log" || fail "client event did not reach the server script"
# admins and bans: Lucia logs in and bans Victim, who is thrown out and refused
"$SIM" join "127.0.0.1:27498" Victim --seconds 8 > "$LOG/victim.log" 2>&1 & V=$!
sleep 1.5
"$SIM" join "127.0.0.1:27498" Lucia --seconds 3 --chat "/bans" --chat "/login ci-admin-pass" --chat "/ban name:Victim 1h testing bans" --chat "/bans" > "$LOG/admin.log" 2>&1 || fail "admin session"
wait "$V" && fail "Victim was not removed"
grep -q "/bans is only for admins" "$LOG/admin.log" || fail "admin command allowed without login"
grep -q "You are an admin now" "$LOG/admin.log" || fail "/login"
grep -q "#1 Victim (name:victim)" "$LOG/admin.log" || fail "/bans list"
grep -q "Banned for 1 h 0 min: testing bans" "$LOG/victim.log" || fail "Victim did not see why"
"$SIM" join "127.0.0.1:27498" Victim --seconds 2 > "$LOG/victim2.log" 2>&1 && fail "banned Victim could join again"
grep -q "You are banned for .*: testing bans" "$LOG/victim2.log" || fail "ban reason not shown on joining"
[ -s "$LOG/modded/data/bans.json" ] || fail "bans.json not written"
# the client script ran, used the downloaded file, moved the player and answered
grep -q "Client scripts running" "$LOG/ma.log" || fail "client scripts did not start"
grep -q "2 spawn points from the downloaded file" "$LOG/ma.log" || fail "client script did not read the downloaded file"
grep -q "\[teleport\] -22[67]0.0" "$LOG/ma.log" || fail "client script did not move the player"
grep -q "Lucia says: loaded 2 spawn points" "$LOG/modded.log" || fail "client script did not answer the server"

# ------------------------------------------------------------ 3. 20 % loss
python3 "$ROOT/scripts/lossy_proxy.py" 27497 27498 0.20 40 > "$LOG/proxy.log" &
PIDS+=($!)
sleep 0.5
"$SIM" join "127.0.0.1:27497" Lossy --seconds 25 --cache "$LOG/cache-c" --expect-files 3 \
  --chat "eins" --chat "zwei" --chat "drei" > "$LOG/mc.log" 2>&1 || fail "download through 20 % loss"
"$SIM" join "127.0.0.1:27498" Witness --seconds 3 > /dev/null 2>&1 || true

for f in query.log a.log b.log menu.log wrongpw.log standard.log mquery.log ma.log mb.log mc.log admin.log victim.log victim2.log modded.log; do
  echo "==== $f"; grep -v '^\[update' "$LOG/$f" || true
done
[ $rc -eq 0 ] && echo "Interop test passed"
exit $rc
