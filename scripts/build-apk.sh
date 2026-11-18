#!/bin/bash
# Build the Darkwatch Android APK (release) and sign it.
#
# Proven procedure from the v28 build (2026-11-18), generalized so it runs
# on any machine with the Android SDK + JDK 17.
#
# Prerequisites (see android/README.md):
#   - the recompiled game code already in android/generated/game/
#     (run build.bat on Windows first, or the recompile steps by hand)
#   - ANDROID_HOME (or ANDROID_SDK_ROOT) pointing at the Android SDK
#   - Java 17+ on PATH
#   - Gradle 8.7 (the wrapper downloads it on first run)
#
# Usage:
#   scripts/build-apk.sh [versionName] [versionCode]
#     versionName defaults to 3.6, versionCode defaults to the current
#     Unix timestamp.
#
# Signing:
#   Gradle signs the release APK with the debug key unless DARKWATCH_KEYSTORE
#   is set (see android/app/build.gradle). To sign with your own keystore,
#   set APK_KEYSTORE to the keystore path and APK_KEYSTORE_PASSWORD /
#   APK_KEY_PASSWORD to its passwords; the script re-signs the Gradle output
#   with apksigner and writes app-release-signed.apk. Only the -signed file
#   is the release — never distribute the bare app-release.apk.
#
# Output: android/app/build/outputs/apk/release/app-release-signed.apk
#   (or app-release.apk, debug-signed by Gradle, when no keystore is given)
set -eu

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LOG="$ROOT/build-apk.log"
exec > >(tee "$LOG") 2>&1

VERSION_NAME="${1:-3.6}"
VERSION_CODE="${2:-$(date +%s)}"
echo "=== Darkwatch Android build: versionName=$VERSION_NAME versionCode=$VERSION_CODE ==="

export GRADLE_USER_HOME="${GRADLE_USER_HOME:-$HOME/.gradle}"
export GRADLE_OPTS="${GRADLE_OPTS:--Djava.net.preferIPv4Stack=true}"
export ANDROID_HOME="${ANDROID_HOME:-$HOME/Android/Sdk}"
export ANDROID_SDK_ROOT="${ANDROID_SDK_ROOT:-$ANDROID_HOME}"
if [ -n "${JAVA_HOME:-}" ]; then export PATH="$JAVA_HOME/bin:$PATH"; fi

cd "$ROOT/android"
echo "Stopping idle daemons..."
./gradlew --stop 2>&1 | tail -3 || true
rm -f app/build/outputs/apk/release/app-release.apk \
      app/build/outputs/apk/release/app-release-signed.apk \
      app/build/outputs/apk/release/app-release-signed.apk.idsig \
      app/build/outputs/apk/release/output-metadata.json

ATTEMPT=1
while [ "$ATTEMPT" -le 3 ]; do
    echo "=== gradle attempt $ATTEMPT: $(date) ==="
    ./gradlew assembleRelease -PversionCode="$VERSION_CODE" -PversionName="$VERSION_NAME" 2>&1 | tail -25
    if [ -f app/build/outputs/apk/release/app-release.apk ]; then
        echo "BUILD OK attempt $ATTEMPT"
        break
    fi
    echo "attempt $ATTEMPT produced no APK; --stop and retry"
    ./gradlew --stop 2>&1 | tail -3 || true
    ATTEMPT=$((ATTEMPT + 1))
    sleep 30
done

APK=app/build/outputs/apk/release/app-release.apk
if [ ! -f "$APK" ]; then echo "BUILD FAILED after 3 attempts"; exit 1; fi

if [ -n "${APK_KEYSTORE:-}" ]; then
    SIGNED=app/build/outputs/apk/release/app-release-signed.apk
    APKSIGNER="$ANDROID_HOME/build-tools/36.1.0/apksigner"
    "$APKSIGNER" sign --ks "$APK_KEYSTORE" \
        --ks-pass "pass:${APK_KEYSTORE_PASSWORD:-android}" \
        --key-pass "pass:${APK_KEY_PASSWORD:-android}" \
        --out "$SIGNED" "$APK"
    "$APKSIGNER" verify --print-certs "$SIGNED"
    ls -l "$SIGNED"; sha256sum "$SIGNED"
    "$ANDROID_HOME/build-tools/36.1.0/aapt2" dump badging "$SIGNED" | head -2
    echo "=== signed APK: $SIGNED ==="
else
    echo "No APK_KEYSTORE set: the APK is debug-signed by Gradle."
    echo "=== APK: $ROOT/android/$APK ==="
    ls -l "$APK"; sha256sum "$APK"
fi
echo "=== build done $(date) ==="
