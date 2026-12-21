#!/bin/bash
set -euo pipefail

here="$(cd -- "$(dirname -- "$0")" && pwd)"
app="/Applications/ReRBR.app/Contents/MacOS"
if [[ ! -x "$app/rerbr" || ! -x "$app/viewer" ]]; then
    echo "Install ReRBR in /Applications before starting the T300 FFB launcher." >&2
    read -r -p "Press Return to close. " _ || true
    exit 1
fi
if ! /usr/bin/xcode-select -p >/dev/null 2>&1; then
    echo "Install Apple's Command Line Tools with xcode-select --install, then rerun." >&2
    read -r -p "Press Return to close. " _ || true
    exit 1
fi

build_dir="$(mktemp -d "${TMPDIR:-/tmp}/t300-rerbr-ffb.XXXXXXXX")"
export T300_FFB_LIBRARY="$build_dir/t300_ffb.dylib"
cleanup() {
    rm -f -- "$T300_FFB_LIBRARY"
    rmdir -- "$build_dir"
}
trap cleanup EXIT

/usr/bin/cc -std=c17 -D_DARWIN_C_SOURCE -dynamiclib -O2 -Wall -Wextra -Werror \
    -framework CoreFoundation -framework IOKit -framework ForceFeedback \
    "$here/t300_ffb.c" -o "$T300_FFB_LIBRARY"

"$app/rerbr" "$@" --viewer "$here/viewer-t300"
