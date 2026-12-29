# Stages 19–24: Runtime Expansion Implementation Contract

Status: implementation plan committed on an isolated feature branch. The systems in this document are NOT marked implemented until compiler, verifier, C++ VM, Rust runtime, Android host and automated tests agree.

## Compatibility rules
- Preserve the existing AL source language and .room v10 reader/writer.
- Do not add opcodes or alter serialized metadata under version 10. Any required serialized change must introduce a new format version and an explicit migration/recompile policy.
- The C++ compiler/desktop VM and Rust CI Runtime must reject the same malformed programs and produce equivalent observable results.
- Browser preview must use the same bytecode validation contract. It must not silently emulate native-only capabilities.
- Preserve source files and report unsupported/lossy conversions; never silently discard code.
- Every host API is capability-gated, bounded, cancellable where applicable, and releases resources on all exits.

## Stage 19 — Arrays
### Language and type-system work
1. Introduce an array type descriptor that represents arbitrary element types and rank, rather than extending the current fixed primitive-array enum indefinitely.
2. Preserve existing int[], string[], boolean[], float[] and double[] source compatibility.
3. Add nested array types and multidimensional allocation/indexing. The grammar must distinguish new int[rows, columns] from nested allocation if both are supported; select and document one canonical syntax before implementation.
4. Add array literals with compile-time homogeneous element checking. Empty literals require an explicit target type.
5. Define row-major layout for rectangular arrays. Jagged arrays are distinct nested arrays and must not be confused with rectangular arrays.
6. Define length semantics per dimension and reject invalid dimension counts, negative lengths and allocation-size overflow.
### Runtime safety
- Check every dimension and index before memory access.
- Enforce maximum dimensions, element count and total allocation bytes.
- Keep arrays type-safe across assignments, parameters, returns and fields.
- Ensure copy/append/remove semantics are explicit; no accidental shallow/deep-copy ambiguity.
- Avoid pointer arithmetic derived from unchecked user input.
Required tests: 1D and 2D reads/writes; 3D indexing; jagged arrays; empty arrays; nested literals; each dimension's bounds; negative/overflow allocation; type mismatch; function parameter/return; serialization round-trip if arrays are package constants.

## Stage 20 — Calls, recursion and stack frames
1. Define one call-frame layout shared by the C++ VM and Rust runtime: function identity, return instruction, locals, operand-stack base, caller linkage and source location.
2. Validate argument count and types before entering a function.
3. Isolate locals per invocation; recursive calls must never overwrite caller locals.
4. Enforce configurable maximum call depth and total VM stack bytes.
5. Detect stack exhaustion before allocating a frame and return a structured runtime error rather than crashing.
6. Define return-value and void-return behavior, including all control-flow paths.
7. Produce bounded stack traces with function and source positions.
Required tests: direct/indirect recursion, deep recursion limit, mutual recursion, nested calls, early returns, argument mismatch, local isolation, frame cleanup after runtime errors and parity between runtimes.

## Stage 21 — Exceptions
### Language contract
- Add try, typed and catch-all catch, throw, and finally.
- Specify catch ordering, rethrow behavior, exception matching, and whether finally may itself throw.
- Exception values carry a stable type/name, message and source location.
- Runtime-generated faults (bounds, arithmetic, allocation, I/O, network and database) map to documented exception categories.
### Execution contract
- Define handler ranges and stack-depth invariants before changing bytecode.
- Unwind frames deterministically; execute every applicable finally exactly once.
- Preserve the original exception when cleanup succeeds. If cleanup throws, define and test the replacement/suppressed-exception policy.
- Reject malformed handler ranges and invalid handler stack states in the verifier.
Required tests: nested handlers, typed/catch-all ordering, rethrow, uncaught trace, finally on normal return/throw/control-flow exit, finally throwing, and resource cleanup during unwind.

## Stage 22 — Shared Native/Browser verifier
Create a language-neutral verifier specification and conformance corpus. Both implementations must validate:
- Header, magic, version, lengths and trailing bytes.
- Type, class, function and constant references.
- Opcode validity and operand constraints.
- Jump targets and reachable control-flow paths.
- Operand-stack height and types at control-flow joins.
- Local-slot and call signature constraints.
- Array rank/type constraints.
- Exception handler ranges and unwind stack states.
- Resource/count limits before allocation.
The conformance corpus must include valid fixtures and deliberately malformed byte streams. Native and Browser CI must consume the same fixtures and compare accept/reject decisions and diagnostic categories. The verifier must not execute bytecode.

## Stage 23 — Standard library
### AL.Files
- App-private sandbox only by default.
- Canonicalize paths and reject traversal, symlink escapes and invalid segments.
- UTF-8 text APIs plus bounded binary/stream APIs.
- Explicit read/write/list/create/delete capabilities.
- Atomic replacement for writes where supported; deterministic close semantics.
- Structured errors for missing files, denied access, quota and I/O failure.
### AL.Network
- HTTPS-first HTTP client with platform TLS validation; no certificate-validation bypass.
- Request method, URL, headers and bounded body; response status, headers and bounded body.
- Connect/read/write timeouts, cancellation and redirect policy.
- Explicit INTERNET capability and clear offline/permission errors.
- No implicit background requests or unbounded response buffering.
### AL.Database
- SQLite-backed local database.
- Parameterized statements only; never concatenate untrusted values into SQL.
- Open/close, execute/query, typed row access, transactions and schema migrations.
- Database path sandboxing, busy timeout, cancellation policy and deterministic handle cleanup.
- Test SQL injection, rollback, migration failure and concurrent access.
The existing file-backed key/value API must remain documented as the legacy first slice until SQLite parity is implemented; do not claim it is relational SQLite.

## Stage 24 — Android native integration
1. Keep Android-specific code behind the JNI host and a narrow Rust/C++ host ABI.
2. Implement Android Files with app-private storage first; SAF access requires an explicit user-selected URI grant.
3. Implement Network using a platform-supported TLS stack and Android INTERNET permission; surface cancellation and lifecycle events.
4. Implement Database using Android SQLite or a verified bundled SQLite backend with the same SQL/transaction semantics.
5. Marshal data safely across JNI; validate nulls, lengths, UTF-8 and exception boundaries. Never allow a C++/Rust panic or Java exception to cross an ABI boundary.
6. Tie handles and asynchronous work to an explicit runtime/session lifecycle. Cancel work and release resources on close/activity teardown.
7. Add permission-denied, process-recreation, offline, low-storage and device ABI tests.
8. Build debug APKs in CI and run emulator install/launch smoke tests before declaring Android integration complete.

## Delivery order and gates
| Order | Deliverable | Gate |
|---|---|---|
| 19A | Generic array type metadata and nested indexing | Existing 1D tests unchanged; new type/bounds tests pass |
| 19B | Rectangular multidimensional allocation | Native/Rust parity; allocation limits tested |
| 20A | Call-frame contract and runtime limits | Recursion and local-isolation tests pass |
| 21A | Exception syntax/AST/semantic model | Invalid catch/throw cases rejected |
| 21B | Versioned exception bytecode and unwinding | Finally and cleanup tests pass in both VMs |
| 22A | Shared verifier specification/corpus | Native and Browser decisions identical |
| 23A | Files capability and sandbox contract | Traversal, quota and permission tests pass |
| 23B | HTTPS client and SQLite backend | TLS, cancellation, injection and transaction tests pass |
| 24A | Android host adapters | JNI boundary and lifecycle tests pass |
| 24B | APK/device validation | CI build plus emulator install/launch pass |

## Repository status policy
This contract is planning/specification only. It does not itself implement any compiler opcode, VM behavior, verifier, network client, SQLite backend or Android permission flow. Update the master implementation plan, roadmap, language spec, room format (only if the format changes), examples and tests alongside each actual implementation slice.
