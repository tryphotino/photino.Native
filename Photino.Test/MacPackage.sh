#!/bin/bash
# Run via make mac-nuget. Check both runtime assets without requiring Rosetta.
set -euo pipefail
universal="$1/x64/Photino.Native.dylib"
lipo "$universal" -verify_arch arm64 x86_64
for cpu in x86_64 arm64; do
    file="$1/nuget/${cpu/x86_64/x64}/Photino.Native.dylib"
    test "$(lipo -archs "$file")" = "$cpu"
    test "$(stat -f %z "$file")" -lt "$(stat -f %z "$universal")"
    vtool -show-build "$file" | grep -E 'minos 14\.0(\.0)?$'
    exports=$(nm -gjU "$file" | sort)
    grep -qx '_Photino_ctor' <<< "$exports"
    test "$exports" = "$(nm -arch "$cpu" -gjU "$universal" | sort)"
    if [[ "$cpu" == arm64 ]]; then
        codesign --verify "$file"
    fi
done
