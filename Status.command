#!/bin/bash
LABEL="org.t300-autoinit.agent"
BASE="$HOME/Library/Application Support/T300AutoInit"
echo "=== Background service ==="
launchctl print "gui/$(id -u)/$LABEL" 2>/dev/null | grep -E 'state =|pid =|last exit code' || echo "Not loaded"
echo
echo "=== Thrustmaster devices ==="
hidutil list | grep -iE 'thrustmaster|0x44f' || echo "No matching HID devices"
echo
echo "=== Recent initialization log ==="
if [[ -f "$BASE/autoinit.log" ]]; then tail -40 "$BASE/autoinit.log"; else echo "No log yet."; fi
echo
read -r -p "Press Return to close. " _ || true
