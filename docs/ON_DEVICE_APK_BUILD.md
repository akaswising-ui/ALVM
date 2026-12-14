# On-device APK building with ALVM Studio

ALVM Studio can build a single-source AL Android Player APK on the same Android phone by delegating the Android packaging stage to the user's Termux installation.

## Build pipeline

1. ALVM's native compiler compiles the selected `.al` file to verified `.room v10` bytecode.
2. ALVM Studio generates the standalone Android Player project ZIP and includes the current device ABI's `libalvm.so`.
3. ALVM Studio writes the project ZIP into a user-selected shared-storage folder.
4. Termux receives an explicit `com.termux.RUN_COMMAND` request. ALVM passes the build runner over Termux's standard-input channel, not as an executable file in shared storage.
5. The runner uses Gradle 8.9, Java 21 and Android SDK Platform 35, then checks the APK contents, alignment and signature.
6. The debug-signed APK is copied into the selected `ALVMBuild/output` folder. ALVM Studio reads Termux's result callback and offers an install action.

AL remains the application source language. Termux is used only as the Android build host; it does not translate AL source into another application language.

## One-time setup

Use a current Termux build from its official F-Droid or GitHub release channel. Open Termux and run:

```sh
termux-setup-storage
mkdir -p ~/.termux
if grep -q '^allow-external-apps=' ~/.termux/termux.properties 2>/dev/null; then
  sed -i 's/^allow-external-apps=.*/allow-external-apps=true/' ~/.termux/termux.properties
else
  printf '\nallow-external-apps=true\n' >> ~/.termux/termux.properties
fi
termux-reload-settings
```

Then open Android Settings → Apps → ALVM Studio → Permissions → Additional permissions and grant **Run commands in Termux environment**. In Android Settings → Apps → Termux → Permissions, allow shared-storage access. On Android 11 and newer, grant **All files access** when the OS requires it. Termux's `termux-setup-storage` command must also complete successfully.

On phones that aggressively stop background apps, set Termux battery usage to **Unrestricted** (or disable battery optimisation for Termux) so Android does not stop Gradle during a long build. Termux documents this as device-dependent.\n\n**Security note:** Termux requires `allow-external-apps=true` for this integration. That setting permits apps granted Termux's Run Command permission to execute commands in the Termux environment. Grant that permission to ALVM Studio only when the installed app is trusted.

Return to ALVM Studio → Convert to APK → **Prepare Termux build tools**. This runs the bundled setup script in Termux. It installs OpenJDK 21, the Android command-line tools, Android SDK Platform 35, Build Tools 35.0.0 and Termux-native Android packaging utilities. The initial SDK and Gradle downloads require an internet connection and several gigabytes of free storage.

## Build

Choose **Build APK on this phone**. On the first use, create and select a writable subfolder under shared internal storage, for example `Download/ALVMBuildStorage`. Android 11+ may prevent the system folder picker from granting the Download root itself. ALVM Studio creates:

- `ALVMBuild/<project>-Android-Project.zip`
- `ALVMBuild/output/<project>-debug.apk`

The build script is passed directly through Termux's stdin extra; no executable script is left in shared storage. The Android picker must return an external-storage `primary:` tree so that Termux can access the same shared path. Removable SD cards and cloud document providers are not accepted for this direct build route.

The output is a debug-signed installable APK. Android still asks the user to approve installation and may require **Install unknown apps** permission for ALVM Studio. A Play Store release requires a separately managed release key and a release-signing configuration.

## Toolchain scope and limits

- The build project contains the prebuilt `libalvm.so` for the ABI of the device that exported it. The NDK is therefore not needed for this Player packaging step. A future AL native-library compilation feature would require a separate Android-compatible NDK integration.
- The build uses Gradle 8.9 with Android Gradle Plugin 8.7.3 and Java 21. Termux-native `aapt2`, `apksigner` and `zipalign` are used instead of executing desktop Linux x86-64 tools on Android ARM64.
- The first build downloads the Gradle distribution and Maven artifacts. Fully offline first-time builds are not supported.
- One `.al` entry source and one `.room v10` module are supported. Multi-source AL module linking is not implemented.
- User AL code is compiled by ALVM's native compiler. The Android Player only hosts the verified bytecode and supported runtime UI APIs.
