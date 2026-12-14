#!/data/data/com.termux/files/usr/bin/bash
set -euo pipefail

fail() {
  echo "ALVM_BUILD_ERROR: $*" >&2
  exit 1
}

PROJECT_ZIP="${1:-}"
OUTPUT_DIR="${2:-}"
APK_NAME="${3:-ALVMApp-debug.apk}"
EXPECTED_PROJECT_SHA256="${4:-}"

[ -n "$PROJECT_ZIP" ] || fail "Project ZIP path was not supplied."
[ -n "$OUTPUT_DIR" ] || fail "APK output folder was not supplied."
[ -f "$PROJECT_ZIP" ] || fail "Project ZIP is not readable: $PROJECT_ZIP"
[[ "$EXPECTED_PROJECT_SHA256" =~ ^[0-9a-f]{64}$ ]] || fail "A valid ALVM project SHA-256 digest was not supplied."
ACTUAL_PROJECT_SHA256="$(sha256sum "$PROJECT_ZIP" | awk '{print $1}')"
[ "$ACTUAL_PROJECT_SHA256" = "$EXPECTED_PROJECT_SHA256" ] || fail "Android project ZIP integrity check failed; the shared file changed after ALVM exported it."
case "$OUTPUT_DIR" in
  /storage/emulated/0/*) ;;
  *) fail "Output folder must be inside shared internal storage (Download is recommended)." ;;
esac
case "$APK_NAME" in
  ""|*/*|*\\*|..*) fail "Invalid APK output file name." ;;
esac

PREFIX="${PREFIX:-/data/data/com.termux/files/usr}"
if [ -f "$HOME/.alvm/android-build-env.env" ]; then
  . "$HOME/.alvm/android-build-env.env"
fi

export JAVA_HOME="${JAVA_HOME:-$PREFIX/lib/jvm/java-21-openjdk}"
export ANDROID_HOME="${ANDROID_HOME:-$HOME/android-sdk}"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
export PATH="$JAVA_HOME/bin:$PREFIX/bin:$ANDROID_HOME/platform-tools:$PATH"

command -v java >/dev/null 2>&1 || fail "Java is missing. In ALVM Studio choose PREPARE TERMUX BUILD TOOLS."
command -v curl >/dev/null 2>&1 || fail "curl is missing. In Termux run: pkg install curl"
command -v unzip >/dev/null 2>&1 || fail "unzip is missing. In Termux run: pkg install unzip"
command -v aapt2 >/dev/null 2>&1 || fail "Termux aapt2 is missing. Run the Termux build-tools setup again."
command -v apksigner >/dev/null 2>&1 || fail "Termux apksigner is missing. Run the Termux build-tools setup again."
command -v zipalign >/dev/null 2>&1 || fail "Termux zipalign is missing. Install the Termux aapt package and rerun setup."
command -v d8 >/dev/null 2>&1 || fail "Termux D8 is missing. Install the Termux d8 package and rerun setup."

ANDROID_JAR="$ANDROID_HOME/platforms/android-35/android.jar"
[ -f "$ANDROID_JAR" ] || fail "Android SDK Platform 35 is missing. Run PREPARE TERMUX BUILD TOOLS in ALVM Studio."

AAPT2_PATH="$(command -v aapt2)"
BUILD_ROOT="$HOME/.alvm/builds"
mkdir -p "$BUILD_ROOT" "$OUTPUT_DIR"
SAFE_NAME="$(basename "$APK_NAME" .apk | tr -cd 'A-Za-z0-9._-')"
[ -n "$SAFE_NAME" ] || SAFE_NAME="ALVMApp"
PROJECT_DIR="$BUILD_ROOT/$SAFE_NAME"
rm -rf "$PROJECT_DIR"
mkdir -p "$PROJECT_DIR"

echo "ALVM: validating Android project archive..."
ZIP_LIST="$BUILD_ROOT/$SAFE_NAME.zip-list.txt"
unzip -Z1 "$PROJECT_ZIP" > "$ZIP_LIST" || fail "Project ZIP is damaged."
while IFS= read -r entry; do
  case "$entry" in
    ""|/*|../*|*/../*|*/..|*\\*) rm -rf "$PROJECT_DIR"; fail "Unsafe path inside project ZIP: $entry" ;;
  esac
done < "$ZIP_LIST"
rm -f "$ZIP_LIST"

echo "ALVM: extracting project..."
unzip -q "$PROJECT_ZIP" -d "$PROJECT_DIR" || fail "Could not extract Android project."
[ -f "$PROJECT_DIR/settings.gradle" ] || fail "Project ZIP does not contain settings.gradle."
[ -f "$PROJECT_DIR/app/build.gradle" ] || fail "Project ZIP does not contain app/build.gradle."
[ -f "$PROJECT_DIR/app/src/main/assets/main.room" ] || fail "Compiled .room v10 module is missing."
ROOM_HEADER="$(od -An -tx1 -N8 "$PROJECT_DIR/app/src/main/assets/main.room" | tr -d ' \\n')"
[ "$ROOM_HEADER" = "414c524d0a000000" ] || fail "Project does not contain verified ALRM .room v10 bytecode."
[ -f "$PROJECT_DIR/app/src/main/jniLibs/arm64-v8a/libalvm.so" ] || {
  [ -f "$PROJECT_DIR/app/src/main/jniLibs/armeabi-v7a/libalvm.so" ] || fail "Bundled ALVM native library is missing."
}

GRADLE_VERSION="8.9"
GRADLE_HOME="$HOME/.alvm/gradle-$GRADLE_VERSION"
GRADLE_BIN="$GRADLE_HOME/bin/gradle"
if [ ! -x "$GRADLE_BIN" ]; then
  CACHE="$HOME/.cache/alvm"
  mkdir -p "$CACHE" "$HOME/.alvm"
  ARCHIVE="$CACHE/gradle-$GRADLE_VERSION-bin.zip"
  CHECKSUM="$ARCHIVE.sha256"
  echo "ALVM: downloading Gradle $GRADLE_VERSION (first build only)..."
  curl -fL --retry 3 "https://services.gradle.org/distributions/gradle-$GRADLE_VERSION-bin.zip" -o "$ARCHIVE"
  curl -fL --retry 3 "https://services.gradle.org/distributions/gradle-$GRADLE_VERSION-bin.zip.sha256" -o "$CHECKSUM"
  EXPECTED="$(awk '{print $1}' "$CHECKSUM")"
  ACTUAL="$(sha256sum "$ARCHIVE" | awk '{print $1}')"
  [ "$EXPECTED" = "$ACTUAL" ] || fail "Gradle archive checksum verification failed."
  unzip -q "$ARCHIVE" -d "$HOME/.alvm"
  rm -f "$ARCHIVE" "$CHECKSUM"
fi

if [ ! -f "$PROJECT_DIR/gradle.properties" ]; then
  : > "$PROJECT_DIR/gradle.properties"
fi
{
  echo "org.gradle.jvmargs=-Xmx1536m -XX:MaxMetaspaceSize=512m -Dfile.encoding=UTF-8"
  echo "org.gradle.workers.max=2"
  echo "org.gradle.daemon=false"
  echo "android.useAndroidX=true"
  echo "android.aapt2FromMavenOverride=$AAPT2_PATH"
} >> "$PROJECT_DIR/gradle.properties"

echo "ALVM: compiling Android Player APK..."
cd "$PROJECT_DIR"
"$GRADLE_BIN" --no-daemon --stacktrace --max-workers=2 :app:assembleDebug

BUILT_APK="$PROJECT_DIR/app/build/outputs/apk/debug/app-debug.apk"
[ -s "$BUILT_APK" ] || fail "Gradle finished without producing app-debug.apk."
unzip -t "$BUILT_APK" >/dev/null || fail "Generated APK failed ZIP integrity verification."
unzip -Z1 "$BUILT_APK" | grep -qx 'AndroidManifest.xml' || fail "APK is missing AndroidManifest.xml."
unzip -Z1 "$BUILT_APK" | grep -qx 'classes.dex' || fail "APK is missing classes.dex."
unzip -Z1 "$BUILT_APK" | grep -qx 'assets/main.room' || fail "APK is missing compiled AL bytecode."
unzip -p "$BUILT_APK" assets/main.room | od -An -tx1 -N8 | tr -d ' \\n' | grep -qx '414c524d0a000000' || fail "APK contains an invalid ALRM .room v10 module."
unzip -Z1 "$BUILT_APK" | grep -Eq '^lib/(arm64-v8a|armeabi-v7a)/libalvm[.]so$' || fail "APK is missing the ABI-matched ALVM native runtime library."
zipalign -c -v 4 "$BUILT_APK" >/dev/null || fail "APK ZIP alignment verification failed."
apksigner verify --verbose "$BUILT_APK" >/dev/null || fail "APK signature verification failed."

OUTPUT_APK="$OUTPUT_DIR/$APK_NAME"
TEMP_OUTPUT="$OUTPUT_APK.tmp"
rm -f "$TEMP_OUTPUT"
cp "$BUILT_APK" "$TEMP_OUTPUT"
chmod 644 "$TEMP_OUTPUT"
mv -f "$TEMP_OUTPUT" "$OUTPUT_APK"
APK_HASH="$(sha256sum "$OUTPUT_APK" | awk '{print $1}')"

echo
echo "ALVM_APK_BUILD_SUCCESS"
echo "ALVM_APK_OUTPUT=$OUTPUT_APK"
echo "ALVM_APK_SHA256=$APK_HASH"
echo "ALVM_APK_SIZE_BYTES=$(wc -c < "$OUTPUT_APK" | tr -d ' ')"
echo "Build type: installable debug APK"
echo "The APK contains your AL .room v10 program and this device's bundled native runtime."
