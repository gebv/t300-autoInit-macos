#!/bin/bash
set -euo pipefail
cd -- "$(dirname -- "$0")"
BASE="$HOME/Library/Application Support/T300AutoInit"
LABEL="org.t300-autoinit.agent"
PLIST="$HOME/Library/LaunchAgents/$LABEL.plist"
DOMAIN="gui/$(id -u)"
SERVICE_NOT_FOUND=113
LOG="$BASE/autoinit.log"
REMOVE_PENDING_PLIST=false

finish() {
  status=$?
  if [[ $status != 0 ]]; then
    if "$REMOVE_PENDING_PLIST"; then
      rm -f -- "$PLIST" "${PLIST%.plist}.tmp" || echo "Could not clean up the login agent files." >&2
    fi
    echo "Installation stopped (code $status). No SIP changes were made."
  fi
  echo
  read -r -p "Press Return to close this window. " _ || true
}
trap finish EXIT
[[ "$(uname -s)" == Darwin && "$(id -u)" != 0 ]] || { echo "Run as your normal macOS user, not root."; exit 1; }
BREW="$(command -v brew || true)"
if [[ -z "$BREW" && -x /opt/homebrew/bin/brew ]]; then BREW=/opt/homebrew/bin/brew; fi
if [[ -z "$BREW" && -x /usr/local/bin/brew ]]; then BREW=/usr/local/bin/brew; fi
[[ -n "$BREW" ]] || { echo "Install Homebrew from https://brew.sh first, then rerun."; exit 1; }
PYTHON="$(command -v python3 || true)"
if [[ -x "$("$BREW" --prefix)/bin/python3" ]]; then PYTHON="$("$BREW" --prefix)/bin/python3"; fi
if [[ -z "$PYTHON" ]]; then echo "Python 3.9+ is required."; exit 1; fi
"$PYTHON" -c 'import sys; assert sys.version_info >= (3,9), "Python 3.9+ required"'
echo "This installs libusb, PyUSB and a per-user login agent. No sudo or SIP changes."
echo "Connect only your T300 in PC mode. Close ReRBR and keep hands clear of the rim."
read -r -p "Continue? [y/N] " answer
[[ "$answer" == y || "$answer" == Y ]] || exit 0
if ! launchctl print "$DOMAIN" >/dev/null; then
  echo "Could not access the current user's login session." >&2
  exit 1
fi
"$BREW" install libusb
LIBUSB="$("$BREW" --prefix libusb)/lib/libusb-1.0.dylib"
[[ -f "$LIBUSB" ]] || { echo "libusb library not found."; exit 1; }
# Stop an existing instance before updating project-owned files.
if launchctl print "$DOMAIN/$LABEL" >/dev/null 2>&1; then
  if ! launchctl bootout "$DOMAIN/$LABEL"; then
    echo "Could not stop the existing agent. Its files were kept." >&2
    exit 1
  fi
else
  status=$?
  if [[ $status != "$SERVICE_NOT_FOUND" ]]; then
    echo "Could not check the agent (launchctl code $status). Its files were kept." >&2
    exit "$status"
  fi
fi
mkdir -p "$BASE" "$(dirname "$PLIST")"
rm -f -- "$PLIST"
cp t300_autoinit.py requirements.txt "$BASE/"
"$PYTHON" -m venv "$BASE/venv"
"$BASE/venv/bin/python" -m pip install --disable-pip-version-check --only-binary=:all: -r "$BASE/requirements.txt"

echo "Trying one hardware initialization before enabling the background agent..."
T300_LIBUSB="$LIBUSB" "$BASE/venv/bin/python" "$BASE/t300_autoinit.py" --once --log-file "$LOG"
echo "Native USB mode was detected. Please verify the steering center in Gamepad Tester."
echo "This utility initializes USB mode only; it does not implement Force Feedback."
read -r -p "Enable automatic initialization at login? [y/N] " answer
[[ "$answer" == y || "$answer" == Y ]] || { echo "Not enabled. Rerun Install.command later."; exit 0; }

REMOVE_PENDING_PLIST=true
"$BASE/venv/bin/python" - "$PLIST" "$BASE" "$LIBUSB" <<'PY'
import os, plistlib, sys
from pathlib import Path
plist, base, lib = map(Path, sys.argv[1:])
data = {
    "Label": "org.t300-autoinit.agent",
    "ProgramArguments": [str(base / "venv/bin/python"), str(base / "t300_autoinit.py"),
                         "--watch", "--log-file", str(base / "autoinit.log")],
    "EnvironmentVariables": {"T300_LIBUSB": str(lib)},
    "RunAtLoad": True,
    "KeepAlive": True,
    "ThrottleInterval": 30,
    "StandardOutPath": "/dev/null",
    "StandardErrorPath": "/dev/null",
}
tmp = plist.with_suffix(".tmp")
tmp.write_bytes(plistlib.dumps(data))
os.chmod(tmp, 0o644)
os.replace(tmp, plist)
PY
/usr/bin/plutil -lint "$PLIST"
launchctl bootstrap "$DOMAIN" "$PLIST"
REMOVE_PENDING_PLIST=false
echo "Installed. Agent runs at login and watches for T300 connections."
echo "Use Status.command to check it and Uninstall.command to remove it."
