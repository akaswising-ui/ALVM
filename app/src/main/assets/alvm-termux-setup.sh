#!/data/data/com.termux/files/usr/bin/bash
set -eu

echo "ALVM Studio - Android build environment setup"
echo "This setup installs a Java/Android SDK toolchain in Termux."
echo "The NDK is not required for the current ALVM Player exporter because it bundles the ABI-matched libalvm.so."

pkg update -y
pkg install -y openjdk-21 curl unzip zip aapt aapt2 apksigner zipalign d8

export JAVA_HOME="$PREFIX/lib/jvm/java-21-openjdk"
if [ ! -x "$JAVA_HOME/bin/java" ]; then
  JAVA_BIN="$(command -v java || true)"
  if [ -z "$JAVA_BIN" ]; then
    echo "ERROR: OpenJDK was not installed correctly." >&2
    exit 1
  fi
  JAVA_HOME="$(dirname "$(dirname "$(readlink -f "$JAVA_BIN")")")"
fi
export JAVA_HOME
export PATH="$JAVA_HOME/bin:$PREFIX/bin:$PATH"

ANDROID_HOME="$HOME/android-sdk"
export ANDROID_HOME
export ANDROID_SDK_ROOT="$ANDROID_HOME"
mkdir -p "$ANDROID_HOME/cmdline-tools"

SDK_MANAGER="$ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager"
if [ ! -x "$SDK_MANAGER" ]; then
  SDK_REVISION="9123335"
  SDK_SHA256="0bebf59339eaa534f4217f8aa0972d14dc49e7207be225511073c661ae01da0a"
  SDK_ARCHIVE="$HOME/.cache/alvm-commandlinetools.zip"
  mkdir -p "$(dirname "$SDK_ARCHIVE")"
  echo "Downloading Android command-line tools..."
  curl -fL --retry 3 "https://dl.google.com/android/repository/commandlinetools-linux-${SDK_REVISION}_latest.zip" -o "$SDK_ARCHIVE"
  printf '%s  %s\n' "$SDK_SHA256" "$SDK_ARCHIVE" | sha256sum -c -
  rm -rf "$ANDROID_HOME/cmdline-tools/latest" "$ANDROID_HOME/cmdline-tools/cmdline-tools"
  unzip -q "$SDK_ARCHIVE" -d "$ANDROID_HOME/cmdline-tools"
  if [ -d "$ANDROID_HOME/cmdline-tools/cmdline-tools" ]; then
    mv "$ANDROID_HOME/cmdline-tools/cmdline-tools" "$ANDROID_HOME/cmdline-tools/latest"
  fi
  rm -f "$SDK_ARCHIVE"
fi

if [ ! -x "$SDK_MANAGER" ]; then
  echo "ERROR: sdkmanager was not found at $SDK_MANAGER" >&2
  exit 1
fi

echo "Accepting Android SDK licenses..."
yes | "$PREFIX/bin/bash" "$SDK_MANAGER" --sdk_root="$ANDROID_HOME" --licenses >/dev/null

echo "Installing Android SDK Platform 35 and Build Tools 35.0.0..."
yes | "$PREFIX/bin/bash" "$SDK_MANAGER" --sdk_root="$ANDROID_HOME" \
  "platforms;android-35" "build-tools;35.0.0" >/dev/null

BUILD_TOOLS="$ANDROID_HOME/build-tools/35.0.0"
mkdir -p "$BUILD_TOOLS"

for tool in aapt aapt2 apksigner zipalign d8; do
  tool_path="$(command -v "$tool" || true)"
  if [ -z "$tool_path" ] || [ ! -x "$tool_path" ]; then
    echo "ERROR: Termux command '$tool' is missing. Install the matching Termux package and run setup again." >&2
    exit 1
  fi
  rm -f "$BUILD_TOOLS/$tool"
  ln -s "$tool_path" "$BUILD_TOOLS/$tool"
done

if [ ! -f "$ANDROID_HOME/platforms/android-35/android.jar" ]; then
  echo "ERROR: Android API 35 android.jar is missing after SDK installation." >&2
  exit 1
fi

mkdir -p "$HOME/.alvm"
cat > "$HOME/.alvm/android-build-env.env" <<EOF
export JAVA_HOME="$JAVA_HOME"
export ANDROID_HOME="$ANDROID_HOME"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
export PATH="$JAVA_HOME/bin:$PREFIX/bin:$ANDROID_HOME/platform-tools:\$PATH"
EOF

echo
echo "ALVM Android build environment is ready."
echo "Java: $(java -version 2>&1 | head -n 1)"
echo "SDK: $ANDROID_HOME"
echo "Platform: android-35"
echo "Build Tools: 35.0.0 (Termux-native aapt2/apksigner/zipalign)"
echo "NDK: not needed for this single-source Player APK workflow."
echo
echo "Return to ALVM Studio and choose Build APK on this phone."
