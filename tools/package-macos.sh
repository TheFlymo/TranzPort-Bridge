#!/bin/bash
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd -P)
build="$root/build/package-arm64"
out="$root/build/package"
identity=-
notary=

usage() {
    echo "Usage: bash tools/package-macos.sh [--build-dir DIR] [--output-dir DIR]"
    echo "                                  [--identity SIGNING_ID] [--notary-profile PROFILE]"
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --help) usage; exit 0 ;;
        --build-dir|--output-dir|--identity|--notary-profile)
            if [[ $# -lt 2 ]]; then usage >&2; exit 2; fi
            case "$1" in
                --build-dir) build=$2 ;;
                --output-dir) out=$2 ;;
                --identity) identity=$2 ;;
                --notary-profile) notary=$2 ;;
            esac
            shift 2 ;;
        *) usage >&2; exit 2 ;;
    esac
done
if [[ $(uname -s) != Darwin || $(uname -m) != arm64 ]]; then
    echo "Build on Apple Silicon macOS with a native arm64 development toolchain." >&2
    exit 1
fi
if [[ -n $notary && $identity == - ]]; then
    echo "Notarization requires a Developer ID Application signing identity." >&2
    exit 2
fi

mkdir -p "$build" "$out"
build=$(cd "$build" && pwd -P)
out=$(cd "$out" && pwd -P)
destination="$out/TranzPort Bridge.app"
if [[ -e $destination || -L $destination ]]; then
    echo "Refusing to replace $destination; move it aside or use a new --output-dir." >&2
    exit 1
fi

cmake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 -DBUILD_TESTING=ON
cmake --build "$build" --config Release
ctest --test-dir "$build" -C Release --output-on-failure
bin="$build"
if [[ -x "$build/Release/tranzport_bridge" ]]; then bin="$build/Release"; fi

stage=$(mktemp -d "$out/.tranzport-package.XXXXXX")
trap 'rm -rf -- "$stage"' EXIT
app="$stage/TranzPort Bridge.app"
contents="$app/Contents"
mkdir -p "$contents/MacOS" "$contents/Frameworks" "$contents/Resources"
cp "$root/app/Info.plist" "$contents/Info.plist"
cp "$bin/TranzPort Bridge" "$bin/tranzport_bridge" "$contents/MacOS/"

helper="$contents/MacOS/tranzport_bridge"
libname=libusb-1.0.0.dylib
lib="$contents/Frameworks/$libname"
linked=$(otool -L "$helper" | awk -v name="$libname" 'NR > 1 {
    sub(/^[ \t]+/,""); sub(/ \(compatibility version .*/,"");
    count = split($0, part, "/"); if (part[count] == name) print
}')
if [[ $linked != /* || ! -f $linked ]]; then
    echo "Could not resolve the libusb dylib linked by the bridge: $linked" >&2
    exit 1
fi
cp -L "$linked" "$lib"
chmod u+w "$lib"
install_name_tool -id "@rpath/$libname" "$lib"
install_name_tool -change "$linked" "@loader_path/../Frameworks/$libname" "$helper"

# Do not rely on development-machine search paths for any bundled binary.
for image in "$helper" "$contents/MacOS/TranzPort Bridge" "$lib"; do
    while IFS= read -r rpath; do
        [[ -z $rpath ]] || install_name_tool -delete_rpath "$rpath" "$image"
    done < <(otool -l "$image" | awk '/cmd LC_RPATH/{getline; getline; sub(/^ *path /,""); sub(/ \(offset [0-9]+\)$/,""); print}')
    while IFS= read -r dependency; do
        case "$dependency" in
            /usr/lib/*|/System/Library/*|@rpath/"$libname"|@loader_path/../Frameworks/"$libname") ;;
            *) echo "Unexpected runtime dependency in $image: $dependency" >&2; exit 1 ;;
        esac
    done < <(otool -L "$image" | awk 'NR > 1 {sub(/^[ \t]+/,""); sub(/ \(compatibility version .*/,""); print}')
done
minimum=$(
    for image in "$helper" "$contents/MacOS/TranzPort Bridge" "$lib"; do
        xcrun vtool -show-build "$image"
    done | awk '
        function newer(a, b, x, y, i) {
            split(a,x,"."); split(b,y,".")
            for (i=1;i<=3;i++) if (x[i]+0 != y[i]+0) return x[i]+0 > y[i]+0
            return 0
        }
        BEGIN { min="13.0" }
        $1=="cmd" { legacy=($2=="LC_VERSION_MIN_MACOSX") }
        $1=="minos" || ($1=="version" && legacy) {
            if (newer($2,min)) min=$2
            legacy=0
        }
        END { print min }
    '
)
plutil -replace LSMinimumSystemVersion -string "$minimum" "$contents/Info.plist"
license="$(pkg-config --variable=libdir libusb-1.0)/../COPYING"
if [[ ! -f $license ]]; then
    echo "Cannot locate the libusb COPYING file at $license." >&2
    exit 1
fi
cp "$license" "$contents/Resources/libusb-COPYING.txt"
printf 'libusb %s · https://libusb.info/\n' "$(pkg-config --modversion libusb-1.0)" \
    > "$contents/Resources/Third-Party-Notices.txt"

signing=(--force --sign "$identity")
if [[ $identity != - ]]; then signing+=(--options runtime --timestamp); fi
codesign "${signing[@]}" "$lib"
codesign "${signing[@]}" "$helper"
codesign "${signing[@]}" "$app"
if [[ -n $notary ]]; then
    ditto -c -k --keepParent "$app" "$stage/notarization.zip"
    xcrun notarytool submit "$stage/notarization.zip" --keychain-profile "$notary" --wait
    xcrun stapler staple "$app"
    xcrun stapler validate "$app"
fi
bash "$root/tests/verify_macos_bundle.sh" "$app"
mv "$app" "$destination"
printf 'Standalone bundle: %s\n' "$destination"
