#!/bin/bash
# Build the user-home macOS Installer package; no installation scripts or privileges.
set -euo pipefail
[[ $# == 2 ]] || { echo "Usage: package-macos.sh PLUGIN_BUNDLE OUTPUT_DIRECTORY" >&2; exit 1; }
bundle="$1"
out="$2"
root="$(cd "$(dirname "$0")/.." && pwd)"
test -f "$bundle/Contents/MacOS/captureiq-dock"
mkdir -p "$out"
stage="$(mktemp -d)"
trap 'rm -rf "$stage"' EXIT
mkdir "$stage/payload"
/usr/bin/ditto "$bundle" "$stage/payload/captureiq-dock.plugin"
/usr/bin/codesign --verify --deep --strict "$stage/payload/captureiq-dock.plugin"
/usr/bin/pkgbuild --root "$stage/payload" \
    --identifier org.captureiq.shorts.pkg --version 0.6.3 \
    --install-location "/Library/Application Support/obs-studio/plugins" \
    --component-plist "$root/packaging/components.plist" \
    "$stage/CaptureIQ-component.pkg"
/usr/bin/productbuild --distribution "$root/packaging/Distribution.xml" \
    --package-path "$stage" "$out/CaptureIQ-Shorts-macOS-arm64.pkg"
