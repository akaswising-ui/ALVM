# ALVM Master Architecture 2.0

This is the layered, modular architecture contract for AL Language and ALVM. The machine-readable source of truth is `runtime/ci-runtime/architecture/alvm-architecture-v2.json`; the Rust CI Runtime embeds and validates this registry.

## Master architecture

```text
                    AL LANGUAGE
                         |
                 AL COMPILER TOOLCHAIN
                         |
              AL INTERMEDIATE REPRESENTATION
                         |
                   AL BYTECODE (.room)
                         |
                   ALVM CORE RUNTIME
                         |
          +--------------+--------------+
          |              |              |
      AL.Core        AL.System       AL.Security
      AL.Data        AL.Network      AL.Cloud
      AL.Graphics    AL.Game         AL.Media
      AL.Mobile      AL.Web          AL.AI
      AL.Database    AL.Robotics     AL.VR / AL.AR
                         |
              +----------+----------+
              |          |          |
          CPU Backend GPU Backend  AI Compute
              |          |          |
          Android     Desktop      AI Hardware
          Windows     Linux
          macOS       Web
          Games       Servers
```

## Seven architecture layers

1. **AL Language** — developer-authored `.al` source and language semantics.
2. **AL Compiler Toolchain** — lexer, parser, AST, semantic analysis, type checker, optimizer, IR lowering and bytecode emitter.
3. **AL Intermediate Representation** — compiler-internal typed representation used for analysis and optimization.
4. **AL Bytecode** — portable, versioned ALRM `.room` artifact. Current format is v10; changes require an explicit migration.
5. **ALVM Core Runtime** — verifier, execution engine, memory services, module dispatcher and host bridge.
6. **Modular Library Ecosystem** — 16 registered modules with public API contracts.
7. **Platform and Hardware Backends** — CPU, GPU, Android, Desktop, Web and AI Compute adapters.

## Module boundaries

Every module owns its public API and implementation. Modules may depend on declared public contracts, not another module's private implementation. Cyclic dependencies are forbidden. `AL.Data` is the broader data-processing and collections layer; `AL.Database` is the persistence/database layer. `AL.VR` and `AL.AR` are separate modules.

| Module | Current status | Scope |
|---|---|---|
| `AL.Core` | partial | Shared runtime foundation; standalone public module facade remains incomplete |
| `AL.System` | partial | System Services |
| `AL.Security` | planned | Security |
| `AL.Data` | partial | Data Processing |
| `AL.Network` | partial | Networking |
| `AL.Cloud` | planned | Cloud Services |
| `AL.Graphics` | partial | Graphics |
| `AL.Game` | partial | Game Development |
| `AL.Media` | planned | Media |
| `AL.Mobile` | partial | Mobile Applications |
| `AL.Web` | planned | Web Development |
| `AL.AI` | planned | Artificial Intelligence |
| `AL.Database` | partial | Database |
| `AL.Robotics` | planned | Robotics |
| `AL.VR` | planned | Virtual Reality |
| `AL.AR` | planned | Augmented Reality |

## Backend contract

| Backend | Status | Target family |
|---|---|---|
| `CPU Backend` | partial | Android, Windows, Linux, macOS, Servers |
| `GPU Backend` | planned | Desktop, Android, Games |
| `Android Backend` | partial | Android |
| `Desktop Backend` | partial | Windows, Linux, macOS |
| `Web Backend` | planned | Web, Servers |
| `AI Compute Backend` | planned | AI Hardware |

A backend status of planned or partial is not a claim that a production backend exists. The existing Android Canvas drawing path is not a general-purpose GPU backend. The Website Builder is not an AL Web runtime. AI Hardware means a future accelerator provider contract, not an available NPU implementation.

## Compatibility and implementation rules

- AL source is compiled; ALVM executes verified `.room` bytecode.
- Compiler, IR, bytecode, verifier and runtime are one compatibility contract.
- The C++ compiler/VM and Rust runtime must preserve supported AL semantics.
- Platform-specific APIs stay behind backend adapters and capability checks.
- A module is implemented only after its AL API, compiler/runtime dispatch, host integration where required and automated tests exist.
- A registry entry, module name or planned API is not proof that the complete engine exists.
- Android app development remains the first delivery priority; it does not narrow the long-term ALVM targets.

## Runtime inspection

```sh
cargo run --manifest-path runtime/ci-runtime/Cargo.toml -- architecture-v2
cargo run --manifest-path runtime/ci-runtime/Cargo.toml -- modules-v2
cargo run --manifest-path runtime/ci-runtime/Cargo.toml -- backends
cargo run --manifest-path runtime/ci-runtime/Cargo.toml -- module-v2 AL.Graphics
cargo run --manifest-path runtime/ci-runtime/Cargo.toml -- backend gpu
```
