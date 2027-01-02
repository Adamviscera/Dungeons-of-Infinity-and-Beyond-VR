#!/usr/bin/env bash
# Builds and signs the Meta Quest 3 VR APK (arm64-v8a) from compiled outputs.
# Expected environment variables (set automatically by .github/workflows/quest-vr.yml):
#   OUT_DIR          Directory containing lib/arm64-v8a/{libmain.so,libSDL2.so,libopenxr_loader.so} and assets/beyond.pack
#   ANDROID_JAR      Path to android.jar (SDK platform)
#   BUILD_TOOLS_DIR  Path to Android build-tools (aapt2, d8, zipalign, apksigner)
#   SDL2_JAVA_DIR    Path to SDL2 android-project java sources
#   REPO_ROOT        Path to repository root
#
# Usage: platforms/quest/make.sh <VERSION_NAME> <VERSION_CODE>
set -euo pipefail

VERSION_NAME="${1:-3.2.0-vr}"
VERSION_CODE="${2:-30200}"
REPO_ROOT="${REPO_ROOT:-$(cd "$(dirname "$0")/../.." && pwd)}"
OUT_DIR="${OUT_DIR:-$REPO_ROOT/build-quest-out}"
PATH="$BUILD_TOOLS_DIR:$PATH"

cd "$OUT_DIR"
rm -rf classes java whole.apk aligned.apk Dungeons-of-Infinity-Quest3-VR.apk
mkdir -p classes java assets

cp -r "$SDL2_JAVA_DIR"/. java/
cp "$REPO_ROOT/engine/android"/*.java java/
cp "$REPO_ROOT/platforms/apk/recompa.json" assets/
if [ -f "$REPO_ROOT/platforms/quest/vr_splash.png" ]; then cp "$REPO_ROOT/platforms/quest/vr_splash.png" assets/vr_splash.png; fi

aapt2 compile --dir "$REPO_ROOT/platforms/apk/res" -o res.zip
aapt2 link res.zip \
    --version-name "$VERSION_NAME" \
    --version-code "$VERSION_CODE" \
    --manifest "$REPO_ROOT/platforms/quest/AndroidManifest.xml" \
    -I "$ANDROID_JAR" \
    -A assets \
    -0 pack \
    -o whole.apk

javac --release 8 -nowarn -Xlint:-options -encoding UTF-8 -cp "$ANDROID_JAR" -d classes $(find java -name '*.java')
d8 --release --lib "$ANDROID_JAR" --min-api 24 --output . $(find classes -name '*.class')

if [ -f lib/arm64-v8a/libmain.so ]; then
    STRIP_BIN="${LLVM_STRIP:-$(command -v llvm-strip || command -v aarch64-linux-android-strip || true)}"
    if [ -n "$STRIP_BIN" ]; then
        "$STRIP_BIN" --strip-unneeded lib/arm64-v8a/libmain.so || true
    fi
fi
# Preserve real build timestamps so Android/Adreno invalidates stale OpenGL shader caches on install.
TZ=UTC zip -q -X -9 whole.apk classes.dex lib/*/*.so
zipalign -P 16 -f 4 whole.apk aligned.apk

KEYSTORE="${SIGN_KEYSTORE:-$OUT_DIR/quest-debug.keystore}"
KS_PASS="${QUEST_KEYSTORE_PASS:-android}"
KEY_ALIAS="${QUEST_KEY_ALIAS:-androiddebugkey}"
KEY_PASS="${QUEST_KEY_PASS:-android}"

if [ ! -f "$KEYSTORE" ]; then
    keytool -genkeypair -v -keystore "$KEYSTORE" -storepass "$KS_PASS" -alias "$KEY_ALIAS" \
        -keypass "$KEY_PASS" -keyalg RSA -keysize 2048 -validity 10000 \
        -dname "CN=Quest3 VR Build,O=BeyondVR,C=US"
fi

apksigner sign --ks "$KEYSTORE" --ks-pass "pass:$KS_PASS" --ks-key-alias "$KEY_ALIAS" \
    --key-pass "pass:$KEY_PASS" --out Dungeons-of-Infinity-Quest3-VR.apk aligned.apk

echo "Built signed Quest 3 VR APK: $OUT_DIR/Dungeons-of-Infinity-Quest3-VR.apk"
