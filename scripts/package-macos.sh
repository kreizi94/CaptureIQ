#!/bin/bash
# Build the user-home macOS Installer package; no installation scripts or privileges.
set -euo pipefail
[[ $# == 2 ]] || { echo "Usage: package-macos.sh PLUGIN_BUNDLE OUTPUT_DIRECTORY" >&2; exit 1; }
bundle="$1"
out="$2"
root="$(cd "$(dirname "$0")/.." && pwd)"
test -f "$bundle/Contents/MacOS/captureiq-dock"
version="$(tr -d '\r\n' < "$root/src/version.txt")"
[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]
mkdir -p "$out"
stage="$(mktemp -d)"
trap 'rm -rf "$stage"' EXIT
mkdir "$stage/payload"
/usr/bin/ditto "$bundle" "$stage/payload/captureiq-dock.plugin"
plugin="$stage/payload/captureiq-dock.plugin"
mkdir -p "$plugin/Contents/Resources"
sed "s/@VERSION@/$version/g" "$root/packaging/manifest.json" > "$plugin/Contents/Resources/manifest.json"
/usr/libexec/PlistBuddy -c "Set :CFBundleShortVersionString $version" "$plugin/Contents/Info.plist"
/usr/libexec/PlistBuddy -c "Set :CFBundleVersion $version" "$plugin/Contents/Info.plist"
# Adding the manifest and changing Info.plist invalidates the original signature.
/usr/bin/codesign --force --sign - --timestamp=none "$plugin"
/usr/bin/codesign --verify --deep --strict "$plugin"
sed "s/@VERSION@/$version/g" "$root/packaging/Distribution.xml" > "$stage/Distribution.xml"
/usr/bin/pkgbuild --root "$stage/payload" \
    --identifier org.captureiq.shorts.pkg --version "$version" \
    --install-location "/Library/Application Support/obs-studio/plugins" \
    --component-plist "$root/packaging/components.plist" \
    "$stage/CaptureIQ-component.pkg"
/usr/bin/productbuild --distribution "$stage/Distribution.xml" \
    --package-path "$stage" "$out/CaptureIQ-Shorts-macOS-arm64.pkg"
