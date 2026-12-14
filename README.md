# ALVM Studio

AL is an independent programming language with its own grammar, lexer, parser, semantic/type analysis, IR, bytecode, verifier and runtime.

The consolidated status, dependencies and acceptance criteria for all remaining subsystems are tracked in [docs/MASTER_IMPLEMENTATION_PLAN.md](docs/MASTER_IMPLEMENTATION_PLAN.md). This is the master feature list; its status table distinguishes implemented, partial and planned work.

The next planned stable release after the current 0.10.01 Beta development line is **1.0.0**. Its requested modules, current implementation status and acceptance gates are tracked in [docs/V1.0.0_RELEASE_SCOPE.md](docs/V1.0.0_RELEASE_SCOPE.md). The scope document does not mark planned work as implemented.

## Language identity

- **Keyword spellings/vocabulary:** AL uses its own grammar with familiar English spellings influenced by Python.
- **Writing style:** Java-like class declarations, braces, semicolons, access modifiers and typed variables.
- **Rules:** C++-influenced strict typing, explicit type checks and compile-time rejection of invalid operations.
- Execution: the C++17 compiler emits binary .room bytecode. The Rust CI Runtime validates and executes bytecode; it does not interpret AL source.

AL is not a renamed Python, Java or C++ runtime.

## Execution pipeline

.al source -> lexer -> parser/AST -> semantic analysis -> type checking -> IR -> compiler -> binary .room v10 -> verifier -> Rust CI Runtime -> output

Android uses a Java host/JNI bridge and the same C++ compiler and Rust runtime. The browser IDE contains a visual preview; native Android Run/Compile/Execute actions use the real compiler and runtime.

## Implemented language features

- Scalar types: int, string, boolean, float and double.
- Arrays: int[], string[], boolean[], float[], double[]; literals, sized allocation, indexing, assignment, length and foreach.
- Integer, float and double arithmetic, comparisons and unary minus. Mixed float/double arithmetic is rejected; no implicit conversion yet.
- Variables, scopes, conditions, while/do-while/for/foreach loops, switch, break, continue and return.
- Functions, recursion, overloading, classes, fields, objects, constructors, inheritance, instance methods and explicit base-constructor calls.
- Simple-variable compound assignments += -= *= /= and prefix/postfix ++ --.
- Native UI calls, 2D shapes, positioned canvas text, `UI.sprite` asset rendering, logical-coordinate touch areas, a 1–60 FPS Android frame callback, AABB overlap checks and vertical gravity integration through `UI.setVelocityY` / `UI.physicsStep`.

## AL Code Options catalogue

The Studio Library Store exposes exactly 10,000 generated, searchable source snippets in ten groups: variables, arithmetic, arrays, conditions, loops, switch, functions, classes/objects, output and native UI/2D calls. Entries are paginated, searchable by category, can be added to the project snippet collection, and export as an `AL-Library-Snippets.txt` reference file (not a compilable `.al` program).

These 10,000 entries are parameterized source templates built only from syntax and native calls already implemented by the C++ AL compiler and Rust CI Runtime. They are not 10,000 new built-in functions, libraries, keywords or VM instructions. The native module slice is documented in docs/AL_NATIVE_MODULE_APIS.md; Audio playback and advanced Graphics remain planned.

## Workspace file manager

The Android File Manager can list and manage multiple independent `.al` source files and `.room` build files. A source-file action menu supports opening, renaming, deleting and selecting the AL package export path. The multi-select screen supports bulk deletion.

The File Manager exposes **Convert to APK** for `.al` files. The exporter compiles the selected source with the native C++ compiler, checks the `.room v10` header, and creates a standalone Android Gradle project ZIP. The ZIP contains the compiled program, a dedicated Android Player Activity, the JNI bridge, and the installed `libalvm.so` (including the Rust CI Runtime) for the phone's current ABI. The Player executes verified `.room` bytecode and renders the supported native text, button, 2D drawing, touch-area and frame-loop UI.

The in-app export is a buildable Android project ZIP, not an APK binary. It includes the Player Activity, compiled `.room v10`, this phone's `libalvm.so`, and a GitHub Actions workflow at `.github/workflows/build-apk.yml`. Open the project in Android Studio (JDK 17, Android SDK 35, Gradle 8.9) or push it to a GitHub repository and download the `AL-Android-Player-APK` Actions artifact. The export targets only the ABI of the device that generated it. The separate `.AL` runtime package format is not an APK. Multi-source module linking is not implemented, so separate `.al` files are managed independently rather than linked into one program.

## On-device Android APK builds

ALVM Studio can build a single-source AL Android Player debug APK on the same phone through Termux. ALVM itself compiles `.al` to `.room v10`; Termux provides the Android packaging stage with Gradle. Setup, permissions, limitations and the build flow are documented in [On-device APK Build](docs/ON_DEVICE_APK_BUILD.md).

## AL application language identity

Every standalone Android app generated from an `.al` source displays **MADE WITH AL** as a persistent footer, including its program screen and startup/error shell. The generated app also exposes `com.alvm.language=AL` in Android manifest metadata and includes `assets/al-language.json` with the language name, `.al` source extension and .room v10 format information.

The generated app's visible language identity is AL. It does not show Java, C++ or Rust as the app's source language in its user interface. Those are implementation details of the Android host and ALVM runtime; the actual app logic remains compiled from AL source and executed as .room bytecode by ALVM. This branding does not claim that every layer of ALVM itself is written in AL.

## Generate a standalone Android APK

ALVM now includes a real APK build script for desktop/CI environments. It compiles the selected AL source with the C++ compiler, validates the `.room v10` header, builds ALVM Studio's Android JNI/Rust runtime library, inserts that library and bytecode into the standalone Player template, then runs Gradle to create an installable debug APK.

Requirements: JDK 17, CMake and a C++17 compiler, Rust/Cargo, Android SDK Platform 35, Build Tools 35.0.0, Android NDK 27.2.12479018, CMake 3.22.1, and Gradle 8.9.

Example from the repository root:

```bash
python3 tools/build_android_apk.py examples/calculator.al \
  --name "AL Calculator" \
  --application-id com.example.alcalculator \
  --abi arm64-v8a \
  --output dist/ALCalculator.apk
```

The generated APK is debug-signed and installable for testing. A Play Store release needs a private release key and a release-signing configuration; the script does not invent or store signing credentials.

GitHub Actions can build a source file already committed in this repository: open **Actions → ALVM Android APK → Run workflow**, select the `.al` repository path, app name, application ID and ABI, then download the `ALVM-Generated-Android-APK` artifact. The workflow builds from the committed source; it cannot read files that exist only in the phone's private workspace.

ALVM Studio does not bundle a private Android SDK, NDK or Gradle distribution inside its APK. On the phone, **Convert to APK → Build APK on this phone (Termux)** installs and invokes the Java/Android SDK/Gradle packaging environment in the user's Termux app. The current Player template already includes the phone's ABI-matched `libalvm.so`, so this APK packaging route does not rebuild native code and does not need the NDK. Desktop Android Studio and GitHub Actions builds remain available. Multi-file module linking is not yet implemented, so the builder currently accepts one `.al` entry program.

## Explicit AL native window gate

A native application window is shown only when the AL program executes `change window "AppTitle";`. `UI.screen(...)`, `UI.game(...)` and view-building calls do not open it by themselves. The statement is parsed and type-checked by the native C++ AL compiler, lowered to the existing `.room v10` `UiCall` instruction, and handled by the Rust CI Runtime. The Android host displays the window only when the runtime returns `visible: true`.

```al
class Main {
    public static void main() {
        change window "MyApp";
        UI.text("status", "Ready");
    }
}
```

## Native AL module APIs

The C++ compiler exposes the AL modules through the existing UiCall instruction in .room v10. The C++ desktop VM and Rust CI Runtime implement the same module operations. The full signature list, argument constraints, sandbox rules and current limitations are in [docs/AL_NATIVE_MODULE_APIS.md](docs/AL_NATIVE_MODULE_APIS.md).

- AL.Core: runtime version, scalar-to-string conversion and runtime assertions.
- AL.Math: same-type numeric abs/min/max/clamp, sign, square root, power, rounding, trigonometry, logarithms and degree/radian conversion.
- AL.String: byte length, ASCII case conversion, trimming, search, prefix/suffix checks, replace and bounded repeat.
- AL.Collections: size, copy, contains, indexOf, append, indexed set/removal and clear for existing primitive arrays (not generic collections).
- AL.Files: safe relative-path text read/write/append, existence, byte size and delete inside the runtime data sandbox.
- AL.System: platform, process uptime and inclusive random integer generation.
- AL.Network: DNS resolution and bounded TCP connectivity probes (not HTTP/TLS).
- AL.Database: persistent, file-backed string key/value storage (not SQLite or SQL).
- AL.UI, AL.Graphics, AL.Game: namespace aliases over the existing UI, 2D drawing, touch, frame-loop and basic physics calls.
- AL.Audio: currently exposes isSupported(), which returns false; playback is not implemented.
- Multi-module source linking: alvm link <entry.al> <module.al>... -o <output.room> combines source units and compiles one verified program.

The C++ and Rust regression suites include a native module integration fixture. The standard library is explicit about boundaries: string length/indexes are UTF-8 byte offsets, Collections are primitive-array helpers, files are sandboxed, Database is a KV file store, Network only resolves/probes TCP, Graphics/Game are a 2D slice, and Audio playback remains unsupported.

## Bytecode and runtime

- Binary .room v10: magic ALRM, versioned structure, typed classes/functions, instruction stream and verifier.
- Rust CI Runtime 2.1.1 supports .room v10 and the existing AL runtime operations.
- Version 9 .room files are intentionally rejected by the v10 runtime. Recompile their .al sources.

## AL application packages

ALPK v1 .AL packages are ZIP archives containing manifest.json, modules/main.room and optional assets/ files.
The Android Studio Package .AL button compiles the open source file with the native compiler, creates a single-module package and opens the Android save picker. The Rust CLI can package assets:

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --parallel
    cargo build --manifest-path runtime/ci-runtime/Cargo.toml --bin alpack
    ./build/alvm compile examples/floating_point.al -o build/main.room
    runtime/ci-runtime/target/debug/alpack create build/FloatingPoint.AL FloatingPoint 1.0.0 build/main.room assets/icon.png
    runtime/ci-runtime/target/debug/alpack verify build/FloatingPoint.AL

ALPK v1 has one entry module. External libraries, dependencies and multiple-module linking are not implemented. .AL packaging does not yet generate a standalone Android APK.

## Test commands

    cargo test --manifest-path runtime/ci-runtime/Cargo.toml --all-targets
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --parallel
    ctest --test-dir build --output-on-failure
    bash tests/run_rust_runtime_e2e.sh build/alvm "$PWD" runtime/ci-runtime/target/debug/ci-runtime runtime/ci-runtime/target/debug/alpack

## Still incomplete

Interfaces, abstract classes, virtual overriding/dynamic dispatch, generics, enums, additional primitive types, maps/sets/lists, exception handling, module imports, remaining standard libraries (collections, files, network, database and audio), multi-module package linking, external dependencies, advanced native input devices, full rigid-body physics and collision response, audio, full 3D rendering, and a complete graphics/asset lifecycle remain planned or partial. Direct on-device APK assembly and release signing are not included; ALVM exports a standalone Android Gradle project ZIP that must be built externally. The Library Store may list a module before its runtime implementation exists; a catalog card is not proof of executable support.

## Studio APK delivery

The `ALVM Android APK` workflow builds and verifies the ALVM Studio debug APK, including the bundled Rust CI Runtime libraries for `arm64-v8a` and `armeabi-v7a`. The `ALVM-Studio-Latest-APK` Actions artifact is retained for 14 days.

To publish the APK as a permanent GitHub Release asset automatically, add a repository Actions secret named `ALVM_RELEASE_TOKEN` containing a fine-grained token with **Contents: Read and write** permission for this repository. Without that optional secret, the build and verified Actions artifact still succeed; only the Release upload is skipped.

