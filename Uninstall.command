#!/bin/bash
set -euo pipefail
LABEL="org.t300-autoinit.agent"
BASE="$HOME/Library/Application Support/T300AutoInit"
PLIST="$HOME/Library/LaunchAgents/$LABEL.plist"
DOMAIN="gui/$(id -u)"
SERVICE_NOT_FOUND=113
echo "Remove T300 AutoInit for the current user? Homebrew and libusb will remain."
read -r -p "Continue? [y/N] " answer
[[ "$answer" == y || "$answer" == Y ]] || exit 0
if ! launchctl print "$DOMAIN" >/dev/null; then
  echo "Could not access the current user's login session. Installed files were kept." >&2
  exit 1
fi
if launchctl print "$DOMAIN/$LABEL" >/dev/null 2>&1; then
  if ! launchctl bootout "$DOMAIN/$LABEL"; then
    echo "Could not stop the agent. Installed files were kept." >&2
    exit 1
  fi
else
  status=$?
  if [[ $status != "$SERVICE_NOT_FOUND" ]]; then
    echo "Could not check the agent (launchctl code $status). Its files were kept." >&2
    exit "$status"
  fi
fi
rm -f -- "$PLIST"
# Remove only files created by this project.
rm -f -- "$BASE/t300_autoinit.py" "$BASE/requirements.txt" "$BASE/autoinit.log" "$BASE/autoinit.log.1" "$BASE/autoinit.log.2"
if [[ -d "$BASE/venv" && ! -L "$BASE/venv" ]]; then rm -rf -- "$BASE/venv"; fi
rmdir "$BASE" 2>/dev/null || true
echo "Removed. Reconnect the wheel to reset its USB mode if desired."
read -r -p "Press Return to close. " _ || true
