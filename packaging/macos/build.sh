#!/bin/bash
# Builds LXPlot.app and LXPlot-<version>-<arch>.dmg on a Mac.
#
#   brew install cmake
#   Qt 6.11 or later with Qt Quick 3D, from Qt's installer or aqtinstall (Homebrew's
#   Qt works too); QT_ROOT_DIR names it, else Homebrew's is used.
#   packaging/macos/build.sh            # the app and the disk image
#   packaging/macos/build.sh --test     # the tests first
#
# The app is signed ad hoc, not with a Developer ID: the first time, macOS
# blocks it until System Settings > Privacy & Security > Open Anyway.
set -euo pipefail

root="$(cd "$(dirname "$0")/../.." && pwd)"
build="$root/build-macos"
# The version set in CMakeLists.txt's project().
version="$(sed -n 's/^project(lxplot VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt")"
arch="$(uname -m)"
# The oldest macOS it runs on, set in Info.plist.in: Qt 6.12's own minimum.
macos="$(plutil -extract LSMinimumSystemVersion raw "$root/packaging/macos/Info.plist.in")"

brew_prefix() { brew --prefix "$1" 2>/dev/null || { echo "Missing: brew install $1" >&2; exit 1; }; }
qt="${QT_ROOT_DIR:-$(brew_prefix qt)}"

mkdir -p "$build"

cmake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$qt" -DCMAKE_OSX_DEPLOYMENT_TARGET="$macos"
cmake --build "$build" -j"$(sysctl -n hw.ncpu)"

if [[ "${1:-}" == "--test" ]]; then
  QT_QPA_PLATFORM=offscreen ctest --test-dir "$build" --output-on-failure
fi

app="$build/LXPlot.app"
# Qt and its QML modules (Quick 3D among them) into the app.
"$qt/bin/macdeployqt" "$app" -qmldir="$root/src" -verbose=1
# Database drivers come along with Qt's QML modules: LXPlot uses none, and some
# look for libraries no Mac has.
rm -rf "$app/Contents/PlugIns/sqldrivers"
codesign --force --deep --sign - "$app"

# A disk image with the app and a link to Applications, to drag it there.
stage="$build/dmg"
rm -rf "$stage"
mkdir -p "$stage"
cp -R "$app" "$stage/"
ln -s /Applications "$stage/Applications"
dmg="$build/LXPlot-$version-$arch.dmg"
rm -f "$dmg"
hdiutil create -volname "LXPlot" -srcfolder "$stage" -ov -format UDZO "$dmg"
echo "$dmg"
