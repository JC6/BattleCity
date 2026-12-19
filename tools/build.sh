#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
build="${BUILD_ROOT:-$PWD/build}"
out="$build/battlecity/$(cat VERSION)"
mkdir -p "$out"
case "${1:-}" in
  test|web)
    cmake -S . -G Ninja -B "$build/native" -DCMAKE_BUILD_TYPE=Release \
        -DWASM_CLANG="${WASM_CLANG:-$(command -v clang++)}"
    if [[ $1 == test ]]; then
      cmake --build "$build/native"
      python3 tests/core/verify.py "$build/native"
    else
      cmake --build "$build/native" --target web
      python3 tools/web_package.py "$build/native/battlecity.wasm" "$out/BattleCity-Web.zip"
    fi
    ;;
  android)
    export ANDROID_NDK_HOME="${ANDROID_NDK_HOME:-${ANDROID_HOME:?Set ANDROID_HOME}/ndk/28.2.13676358}"
    abi=armeabi-v7a
    cmake -S . -G Ninja -B "$build/android" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
        -DANDROID_ABI="$abi" -DANDROID_PLATFORM=android-34 -DANDROID_STL=c++_static \
        -DCMAKE_LIBRARY_OUTPUT_DIRECTORY="$build/android/libs/$abi"
    cmake --build "$build/android"
    "${GRADLE_BIN:-gradle}" -p runtime/android -PnativeDir="$build/android/libs" \
        assembleDebug testDebugUnitTest
    cp runtime/android/build/outputs/apk/debug/BattleCity-debug.apk "$out/BattleCity.apk"
    ;;
  *)
    echo "Usage: bash tools/build.sh {test|web|android}" >&2
    exit 2
    ;;
esac
