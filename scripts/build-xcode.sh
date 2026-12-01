#!/bin/sh
# Build with the existing Makefile, then provide the native Xcode executable.
# Xcode owns ProcessInfoPlistFile; this phase must not overwrite that plist.
set -eu
: "${SRCROOT:?Run this script from the Ath10kMac Xcode target.}"
: "${TARGET_BUILD_DIR:?Missing Xcode TARGET_BUILD_DIR.}"
: "${EXECUTABLE_PATH:?Missing Xcode EXECUTABLE_PATH.}"
cd "$SRCROOT"
make kext

built="$SRCROOT/build/out/Ath10kMac.kext/Contents/MacOS/Ath10kMac"
if [ ! -s "$built" ]; then
    echo "error: Makefile did not produce the kext executable: $built" >&2
    exit 1
fi
xcrun lipo "$built" -verify_arch x86_64

destination="$TARGET_BUILD_DIR/$EXECUTABLE_PATH"
mkdir -p "$(dirname "$destination")"
if [ "$built" != "$destination" ]; then
    cp "$built" "$destination"
fi
chmod 755 "$destination"
test -s "$destination"
cmp -s "$built" "$destination"
echo "Ath10kMac Xcode executable ready: $destination"
