#!/bin/sh
# Builds Euclid's engine (euclid-core: sequencer, Mutable Instruments DSP, sound engine) for Android arm64 as static
# libraries the Projucer project links (Euclid.jucer: externalLibraries). Run before the Gradle build.
#   ANDROID_SDK=/opt/android ./android/build-engine.sh
set -e
SDK=${ANDROID_SDK:-/opt/android}
NDK=${ANDROID_NDK:-$SDK/ndk/26.2.11394342}
CMAKE=${CMAKE:-$SDK/cmake/3.22.1/bin/cmake}
CORE=$(cd "$(dirname "$0")/../../core" && pwd)
$CMAKE -S "$CORE" -B "$CORE/build-android-arm64" -G Ninja -DCMAKE_MAKE_PROGRAM="$SDK/cmake/3.22.1/bin/ninja" \
  -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26 \
  -DCMAKE_BUILD_TYPE=Release
$CMAKE --build "$CORE/build-android-arm64" -j8
