# ALVM Master Architecture

This document is the architecture contract for the AL language and ALVM Studio. The machine-readable source of truth is the Rust runtime registry at runtime/ci-runtime/architecture/alvm-architecture.json. The CI Runtime validates that registry and exposes it through an inspection CLI.

## Master pipeline

```text
                         AL LANGUAGE (.al)
                                |
                                v
                         AL COMPILER
                 lexer -> parser -> AST -> semantic
                    analysis -> type checker -> IR
                                |
                                v
                    AL INTERMEDIATE CODE (.room)
                       ALRM binary, format v10
                                |
                                v
                          ALVM RUNTIME
                 verifier -> execution -> dispatch
                                |
             +------------------+------------------+
             |                  |                  |
        AL.Graphics         AL.Network           AL.AI
        AL.Game             AL.Web               AL.Data
        AL.Mobile           AL.System            AL.Media
             |                  |                  |
          GPU / CPU          Web / Server       AI Hardware
             |
      Android / Desktop / Web / Games
```

The lower backend groups are target families, not a statement that every backend is already available. Exact implementation state is recorded in the JSON registry and in the output of the runtime architecture command.

## Layer responsibilities

| Layer | Current implementation | Contract |
|---|---|---|
| AL Language | .al source with AL grammar and strict type rules | Application logic is authored in AL. |
| AL Compiler | Native C++17 compiler | Lexer, parser, AST, semantic/type analysis, internal IR and bytecode lowering. |
| AL Intermediate Code | Binary .room / ALRM v10 | Portable versioned instructions, class/function metadata and references. |
| ALVM Runtime | Rust CI Runtime; C++ desktop VM remains available for regression parity | Verify bytecode before execution; dispatch native operations through the runtime/host boundary. |
| Platform host | Android Java/JNI host plus native libraries; desktop CLI | Lifecycle, platform UI and native service adapters; it must not contain AL application rules. |

The compiler's internal IR is a compiler-stage representation. The portable artifact passed to the runtime is serialized .room v10 bytecode. They are related but are not the same representation.

## Nine domain modules

| Module | Current state | Implemented foundation | Major remaining scope |
|---|---|---|---|
| AL.Graphics | Partial | 2D primitives, sprites and Android Canvas rendering | 3D, GPU resources, camera, scene graph, shaders and asset lifecycle |
| AL.Network | Partial | DNS resolution and bounded TCP probe | HTTP/HTTPS, TLS, response handling, cancellation and permission model |
| AL.AI | Planned | No native AI module API yet | Model/tensor runtime, inference and CPU/GPU/NPU providers |
| AL.Game | Partial | 2D elements, touch, frame callbacks, AABB checks and vertical gravity | Scene/entity lifecycle, full physics, 3D and advanced input |
| AL.Web | Planned | The separate Website Builder is an IDE tool, not an AL web runtime | Browser/WebAssembly and server targets |
| AL.Data | Partial | Primitive-array helpers, sandboxed text files and file-backed key/value storage | Typed collections, SQLite/transactions, serialization and migrations |
| AL.Mobile | Partial | Android host/JNI bridge and a single-source APK build path | AL.Mobile API, lifecycle/permissions, multi-module packages and other mobile hosts |
| AL.System | Partial | Platform identifier, uptime, random integer and data sandbox | Capability-based system services, tasks/threads and broader device APIs |
| AL.Media | Planned | Audio capability probe reports unsupported; no playback engine | Audio/video decode, playback, mixing, camera and media lifecycle |

These names define the target domains. Existing lower-level APIs such as AL.Files, AL.Database, AL.Collections and AL.Audio remain separately named compatibility APIs until a real AL.Data or AL.Media facade is implemented. The registry does not silently relabel them as a complete top-level module.

## Platform and hardware targets

- **CPU:** implemented execution target for the C++ compiler and desktop/Rust runtime paths.
- **GPU:** planned as a general AL rendering/compute backend. The current Android Canvas drawing path is not a general GPU API.
- **Web/Server:** planned. The Website Builder does not constitute an AL browser or server runtime.
- **AI Hardware:** planned. There is no current AL NPU or accelerator runtime.

## Bytecode and compatibility rules

1. The Rust CI Runtime accepts verified .room bytecode only; it does not parse AL source.
2. The current bytecode format is .room v10. Do not add opcodes or serialized fields without a format migration decision.
3. The C++ compiler/desktop VM and Rust CI Runtime must agree on valid programs, errors and runtime results.
4. Android continues to use the C++ compiler and the Rust runtime through JNI.
5. Native host code adapts platform services and rendering. Game/application logic belongs in AL.
6. A capability becomes Implemented only after compiler/API integration, runtime behavior, host behavior where needed and automated tests are present.

## Inspect the architecture from the runtime

After building the Rust runtime:

```sh
cargo run --manifest-path runtime/ci-runtime/Cargo.toml -- architecture
cargo run --manifest-path runtime/ci-runtime/Cargo.toml -- modules
cargo run --manifest-path runtime/ci-runtime/Cargo.toml -- module AL.Graphics
```

The commands emit JSON from the same registry embedded into the Rust runtime at build time. Scripts and CI can inspect the module map without duplicating definitions in application code.

## Development direction

The full nine-module architecture remains the target. The first practical implementation priority is AL.Mobile so AL can produce useful applications; this does not remove or demote Graphics, Network, AI, Game, Web, Data, System or Media from the architecture. Compiler and runtime contracts remain extensible for all targets from the start.
