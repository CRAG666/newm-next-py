#!/bin/sh
# run.sh <start-newm> <default configuration> <test configuration>
# Starts it headless, the test configuration ends it on its own
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
unset WAYLAND_DISPLAY DISPLAY DBUS_SESSION_BUS_ADDRESS
export XDG_RUNTIME_DIR="$dir" HOME="$dir" WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1

fail() { cat "$dir/log"; echo "FAILED: $1"; exit 1; }

timeout 30 "$1" -c "$3" > "$dir/log" 2>&1 || fail "exit status $?"
grep -q "Config:" "$dir/log" && fail "error in the configuration"
grep -q STARTED "$dir/log" || fail "on_startup"
grep -q RECONFIGURED "$dir/log" || fail "on_reconfigure"

mkdir -p "$dir/.config/newm"
cp "$2" "$dir/.config/newm/config.py"
"$1" > "$dir/log" 2>&1 &
sleep 2
kill -TERM $! || fail "gone"
wait $! || fail "exit status $?"
grep -q "Config:\|Error loading" "$dir/log" && fail "error in the default configuration"
exit 0
