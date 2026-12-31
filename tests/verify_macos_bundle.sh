#!/bin/bash
set -euo pipefail
[[ $# -eq 1 ]] || { echo "Usage: $0 APP_BUNDLE" >&2; exit 2; }
app=$1
plist="$app/Contents/Info.plist"
menu="$app/Contents/MacOS/TranzPort Bridge"
helper="$app/Contents/MacOS/tranzport_bridge"
dylib="$app/Contents/Frameworks/libusb-1.0.0.dylib"
usb_link='@loader_path/../Frameworks/libusb-1.0.0.dylib'
usb_id='@rpath/libusb-1.0.0.dylib'

plutil -lint "$plist"
[[ $(plutil -extract CFBundleIdentifier raw -o - "$plist") == com.tranzport.bridge ]]
[[ $(plutil -extract CFBundleExecutable raw -o - "$plist") == "TranzPort Bridge" ]]
[[ $(plutil -extract LSUIElement raw -o - "$plist") == true ]]
[[ -s "$app/Contents/Resources/libusb-COPYING.txt" ]]
for image in "$menu" "$helper" "$dylib"; do
    [[ $(lipo -archs "$image") == arm64 ]]
    links=$(otool -L "$image" | awk 'NR > 1 {sub(/^[ \t]+/,""); sub(/ \(compatibility version .*/,""); print}')
    found=false
    while IFS= read -r link; do
        case "$link" in
            /usr/lib/*|/System/Library/*) ;;
            "$usb_link") [[ $image == "$helper" ]]; found=true ;;
            "$usb_id") [[ $image == "$dylib" ]] ;;
            *) echo "Unbundled library in $image: $link" >&2; exit 1 ;;
        esac
    done <<< "$links"
    if [[ $image == "$helper" && $found != true ]]; then
        echo "Helper does not link the bundled libusb" >&2
        exit 1
    fi
done
codesign --verify --deep --strict "$app"
printf 'Verified arm64 bundle and embedded signatures (macOS %s+): %s\n' \
    "$(plutil -extract LSMinimumSystemVersion raw -o - "$plist")" "$app"
