# Native AL module API contract

This document describes the first native module slice implemented on the
`feature/al-native-modules-linking` branch. The APIs below are compiled by the
C++ AL compiler and executed by both the C++ desktop VM and Rust CI Runtime
through the existing `.room v10` `UiCall` instruction.

## AL.Core

- `string AL.Core.version()`: runtime version string.
- `string AL.Core.toString(int|string|boolean|float|double value)`: scalar value conversion.
- `void AL.Core.assert(boolean condition, string message)`: fails execution when condition is false.

## AL.Math

- `int|float|double AL.Math.abs(number value)`: same-type absolute value.
- `int|float|double AL.Math.min(number left, number right)` / `max`: same-type operands.
- `int|float|double AL.Math.clamp(number value, number minimum, number maximum)`: all three operands have the same type.
- `int AL.Math.sign(number value)`: -1, 0 or 1.
- `double AL.Math.sqrt(double value)`, `pow(double base, double exponent)`.
- `int AL.Math.floor(double value)`, `ceil(double value)`, `round(double value)`.
- `double AL.Math.sin(double)`, `cos(double)`, `tan(double)`, `asin(double)`, `acos(double)`, `atan(double)`, `atan2(double y, double x)`.
- `double AL.Math.log(double)`, `log10(double)`, `exp(double)`, `radians(double degrees)`, `degrees(double radians)`.

Trigonometric functions take and return radians. Domain errors and non-finite
results are reported by the runtime. The existing type model requires exact
numeric types; implicit int/float/double conversion is not introduced here.

## AL.String

- `int AL.String.length(string value)`: UTF-8 byte length, not Unicode grapheme count.
- `string AL.String.upper(string value)` / `lower`: ASCII case conversion.
- `string AL.String.trim(string value)`: trims ASCII whitespace at both ends.
- `boolean AL.String.isEmpty(string value)`.
- `boolean AL.String.contains(string value, string search)`.
- `boolean AL.String.startsWith(string value, string prefix)` / `endsWith`.
- `int AL.String.indexOf(string value, string search)` / `lastIndexOf`: UTF-8 byte offset, or -1.
- `string AL.String.replace(string value, string search, string replacement)`: replaces non-overlapping occurrences; empty search leaves the input unchanged.
- `string AL.String.repeat(string value, int count)`: count 0..100000 and output at most 1 MiB.

## AL.Collections

These first APIs operate on AL's existing fixed-size primitive arrays. They do
not implement generic `List<T>`, `Map<K,V>` or `Set<T>`.

- `int AL.Collections.size(array)`.
- `array AL.Collections.copy(array)`: shallow copy.
- `boolean AL.Collections.contains(array, element)`.
- `int AL.Collections.indexOf(array, element)`: -1 when absent.
- `array AL.Collections.append(array, element)`: returns the array reference after appending.
- `array AL.Collections.removeAt(array, int index)`: mutates and returns the array.
- `void AL.Collections.set(array, int index, element)`.
- `array AL.Collections.clear(array)`: clears and returns the array.

Type and bounds checks follow the underlying primitive-array implementation.

## AL.Files

The file APIs are confined to an application data sandbox. Set
`ALVM_DATA_DIR` to select the root during CLI/testing; otherwise the runtime
uses `.alvm-data` under its working directory. Paths must be relative, use
safe ASCII path segments, and cannot contain `.` or `..` segments.

- `boolean AL.Files.exists(string path)`.
- `string AL.Files.readText(string path)`: UTF-8 text, maximum 1 MiB.
- `boolean AL.Files.writeText(string path, string content)`.
- `boolean AL.Files.appendText(string path, string content)`.
- `int AL.Files.size(string path)`: byte size, maximum 1 MiB.
- `boolean AL.Files.delete(string path)`: false when the file does not exist.

These are sandboxed text-file operations, not unrestricted filesystem access,
streams, or Android Storage Access Framework permission grants.

## AL.System

- `string AL.System.platform()`: platform identifier.
- `int AL.System.uptimeMillis()`: time since the current runtime process started.
- `int AL.System.randomInt(int minimum, int maximum)`: inclusive range.

No private device identifiers, contacts, sensors or Android permissions are
exposed by this first slice.

## AL.Network

- `string AL.Network.resolve(string host)`: DNS lookup returning one numeric IP address.
- `boolean AL.Network.canConnect(string host, int port, int timeoutMillis)`: TCP connect probe; port 1..65535, timeout 1..30000 ms.

This is not an HTTP client. HTTPS/TLS requests, headers, response bodies,
cancellation and app-level permission prompts are not implemented.

## AL.Database

- `boolean AL.Database.put(string database, string key, string value)`.
- `string AL.Database.get(string database, string key, string fallback)`.
- `boolean AL.Database.contains(string database, string key)`.
- `boolean AL.Database.remove(string database, string key)`.

This first implementation is a small, deterministic, file-backed string
key/value store (hex-encoded records under the sandbox's `database/` folder).
It is not SQLite, SQL, a relational schema, transactions or migrations.

## AL.UI, AL.Graphics and AL.Game

These namespace aliases resolve to the existing native UI/game `UiCall` APIs.
The available slice includes screen/game title selection, text, buttons,
integer UI state, rectangle/circle/line drawing, sprites, touch hit areas,
frame-loop callbacks, simple vertical gravity integration and AABB collision
checks. They do not represent a complete widget framework, full graphics
pipeline or general-purpose game engine.

Examples of the alias syntax:

```al
AL.UI.screen("Settings");
AL.UI.text("status", "Ready");
AL.Graphics.rect("panel", 10, 10, 200, 80, 4294901760);
AL.Game.game("Touch Demo");
AL.Game.touchArea("left", 0, 0, 80, 80, "onTouch");
```

The graphics slice is 2D. It does not include a 3D renderer, GPU abstraction,
scene graph, skeletal animation or a full physics solver.

## AL.Audio

- `boolean AL.Audio.isSupported()`: currently returns false in both runtimes.

Audio playback, decoding, mixing, volume, streaming and Android lifecycle
integration are not implemented. This API reports the limitation instead of
pretending audio playback works.

## Multi-module source linking

The desktop CLI provides an initial source-unit linker:

```sh
alvm link examples/modules/LinkedMain.al examples/modules/LinkedMath.al -o build/linked.room
alvm run build/linked.room
```

The linker concatenates the supplied AL source units in the specified order,
then runs the ordinary parser, semantic analyzer, IR generator, bytecode
lowerer, verifier and `.room v10` serializer once. The files must contain
valid top-level AL declarations, symbol names must be unique, and there must
be exactly one entry-point `main`.

This is not yet a separately compiled module object format, import/export
visibility model, versioned dependency solver, cycle detector, incremental
build cache or multi-module ALPK manifest. The existing `.AL` package format
remains single-entry-module.


## Additional math APIs

- `double AL.Math.hypot(double x, double y)`: overflow-resistant Euclidean magnitude.
- `double AL.Math.lerp(double from, double to, double amount)`: linear interpolation; `amount` is not clamped and therefore also supports extrapolation.
- Both functions are implemented by the C++ compiler/type checker, C++ desktop VM and Rust CI Runtime through the existing `UiCall` instruction. No new `.room` opcode or format revision is required.
