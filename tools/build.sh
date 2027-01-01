#!/bin/bash
# OTADisabler (iOS 27) build script - cross-compiles the arm64e helper + tweak
# dylib and packages them as a roothide .deb for Irisin.
#
# Requirements (Windows Git Bash / MSYS2, or any host with LLVM 20):
#   clang (with arm64e iOS target), ld.lld (Mach-O ld64 flavor), python 3
# Override tool locations with:  CL=/path/to/clang LD=/path/to/ld.lld
set -e

# MSYS/Git Bash must not rewrite "/usr/lib/..." link arguments into C:/... paths
export MSYS2_ARG_CONV_EXCL='*'
export MSYS_NO_PATHCONV=1

cd "$(dirname "$0")/.."
CL="${CL:-/c/Program Files/Windhawk/Compiler/bin/clang-20.exe}"
LD="${LD:-/c/Program Files/Windhawk/Compiler/bin/ld.lld.exe}"
BUILD=".build"
STUBS="$BUILD/stubs"
PKG="$BUILD/pkgroot"

rm -rf "$BUILD"
mkdir -p "$STUBS" "$PKG"

# ---------------------------------------------------------------- stub dylibs
# Tiny Mach-O dylibs used only to give the linker LC_LOAD_DYLIB entries with the
# real install names; symbols resolve at runtime through -undefined dynamic_lookup.
"$CL" -target arm64e-apple-ios27.0 -O2 -c -fno-stack-protector -o "$STUBS/empty.o" tools/empty.c
mkstub() {
  "$LD" -flavor darwin -arch arm64e -platform_version ios 27.0 27.0 -dylib \
    -adhoc_codesign -undefined dynamic_lookup -install_name "$2" \
    -o "$STUBS/$1" "$STUBS/empty.o"
}
mkstub libSystem.B.dylib /usr/lib/libSystem.B.dylib
mkstub libsqlite3.dylib /usr/lib/libsqlite3.dylib
mkstub libobjc.A.dylib /usr/lib/libobjc.A.dylib
mkstub libsubstrate.dylib /usr/lib/libsubstrate.dylib
mkstub libellekit.dylib /usr/lib/libellekit.dylib
mkstub Foundation /System/Library/Frameworks/Foundation.framework/Foundation
mkstub CoreFoundation /System/Library/Frameworks/CoreFoundation.framework/CoreFoundation

# ---------------------------------------------------------------- helper tool
"$CL" -target arm64e-apple-ios27.0 -O2 -c -fno-stack-protector -o "$BUILD/ctl.o" src/otadisablerctl.c
"$LD" -flavor darwin -arch arm64e -platform_version ios 27.0 27.0 -execute \
  -no_adhoc_codesign -undefined dynamic_lookup -e _main \
  -o "$BUILD/otadisablerctl" "$BUILD/ctl.o" \
  "$STUBS/libSystem.B.dylib" "$STUBS/CoreFoundation" "$STUBS/libsqlite3.dylib"
python tools/sign.py "$BUILD/otadisablerctl" src/entitlements.plist

# ---------------------------------------------------------------- guard tweak
"$CL" -target arm64e-apple-ios27.0 -O2 -c -fno-stack-protector -o "$BUILD/guard.o" src/guard.c
"$LD" -flavor darwin -arch arm64e -platform_version ios 27.0 27.0 -dylib \
  -no_adhoc_codesign -undefined dynamic_lookup -install_name /usr/lib/TweakInject/OTADisabler.dylib \
  -o "$BUILD/OTADisabler.dylib" "$BUILD/guard.o" \
  "$STUBS/libSystem.B.dylib" "$STUBS/libobjc.A.dylib" \
  "$STUBS/CoreFoundation" "$STUBS/Foundation"
python tools/sign.py "$BUILD/OTADisabler.dylib"

# ---------------------------------------------------------------- stage + pack
cp -a package/. "$PKG/"
mkdir -p "$PKG/usr/libexec/otadisabler" "$PKG/usr/lib/TweakInject" "$PKG/usr/share/doc/otadisabler"
cp "$BUILD/otadisablerctl" "$PKG/usr/libexec/otadisabler/otadisablerctl"
cp "$BUILD/OTADisabler.dylib" "$PKG/usr/lib/TweakInject/OTADisabler.dylib"
[ -f README.md ] && cp README.md "$PKG/usr/share/doc/otadisabler/README.md"
[ -f LICENSE ] && cp LICENSE "$PKG/usr/share/doc/otadisabler/LICENSE"

chmod 755 "$PKG/usr/libexec/otadisabler/otadisablerctl" "$PKG/usr/lib/TweakInject/OTADisabler.dylib"
chmod 644 "$PKG/usr/lib/TweakInject/OTADisabler.plist"
chmod 755 "$PKG/DEBIAN/postinst" "$PKG/DEBIAN/prerm" "$PKG/DEBIAN/postrm"

VERSION="$(awk '/^Version:/{print $2}' package/DEBIAN/control)"
ARCH="$(awk '/^Architecture:/{print $2}' package/DEBIAN/control)"
# Installed-Size (KB) in control
SIZE_KB="$(du -sk "$PKG" | awk '{print $1}')"
if grep -q '^Installed-Size:' "$PKG/DEBIAN/control"; then
  sed -i "s/^Installed-Size:.*/Installed-Size: $SIZE_KB/" "$PKG/DEBIAN/control"
else
  printf 'Installed-Size: %s\n' "$SIZE_KB" >> "$PKG/DEBIAN/control"
fi

OUT="dist/OTADisabler_${VERSION}_${ARCH}.deb"
python tools/mkdeb.py "$PKG" "$OUT"
echo "Package: $OUT"
