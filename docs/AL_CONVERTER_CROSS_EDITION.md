# AL Converter — Native and Browser Editions

## Shared contract

Both editions target the canonical binary ALRM .room format, version 10. Native compilation remains the authoritative AL source compiler. Browser compilation must emit the same bytecode contract for the supported subset; the Browser Edition's historical JSON ROOM v2 format remains a Browser runtime interchange format and is not the canonical native format.

## Native runtime integration

The Rust CI Runtime exports two interfaces:

- Rust: `ci_runtime::analyze_cross_edition_room_bytes(bytes, target)`
- C ABI: `ci_runtime_analyze_cross_edition_room_json(bytes, length, target)`

The C ABI returns an allocated UTF-8 JSON string. Release it with `ci_runtime_plugin_free_string`. The function accepts a pointer to the complete .room byte buffer, its byte length, and a NUL-terminated target string (`browser` or `native`).

The analyzer parses and verifies the canonical v10 file before reporting compatibility. It never mutates the input buffer and never strips unsupported instructions.

## Current portable conversion slice

The Browser Edition currently converts this scalar instruction subset:

- PUSH_INT, PUSH_STRING, PUSH_BOOL, PUSH_FLOAT, PUSH_DOUBLE
- LOAD, STORE
- ADD, SUB, MUL, DIV, MOD, NEG, NOT
- EQ, NE, LT, GT, LE, GE, AND, OR
- JUMP, JUMP_FALSE, PRINT, HALT

The Browser converter accepts one global `void main()` function, no classes, no helper functions, and no host API calls. Browser-to-Native conversion compiles supported Browser AL source and emits the canonical ALRM v10 binary layout. Native-to-Browser conversion validates the v10 sections and imports the portable subset into the current Browser runtime.

## Studio converter currently implemented

The offline Studio UI includes an AL Converter panel with both directions:

- Native → Browser reads canonical ALRM .room v10, checks the header, sections, function shape, scalar opcodes, local slots and jump destinations, then writes the Browser ALVM ROOM v1 container.
- Browser → Native reads the Browser ALVM ROOM v1 container, validates instructions, local slots and branch targets, then writes canonical ALRM .room v10 with one global void main() function.
- Unsupported instructions block export and are listed with instruction locations. The converter does not delete unsupported instructions or modify the selected source file.
- Native-to-Browser reports loss of source variable names and declared types because those are not serialized in native .room v10. It creates synthetic slot_N names with dynamic Browser types.
- Browser-to-Native reports that Browser variable names and declarations are not represented in the native .room v10 function metadata.

## Explicitly unsupported in this slice

Arrays, object allocation, fields, helper functions, recursion, generics, native host APIs, browser host APIs, UI_CALL adapters, Browser GAME_CALL preview shortcuts, and full Native/Browser graphics or networking parity are not converted. Such programs fail conversion with a compatibility diagnostic. The original source and bytecode remain unchanged.

## Required next milestones

1. Add shared verifier and bytecode parity fixtures for C++ Native, Rust Native, and Browser.
2. Implement array and function/call mappings.
3. Add explicit host adapters for AL.Files, AL.Network, AL.Database, AL.UI, AL.Graphics, AL.Game and browser DOM/Canvas/Fetch/Storage APIs.
4. Add dependency-aware translation and source maps before any semantics-changing API rewrite.
5. Add Native Studio UI that calls the C ABI analyzer and displays the same compatibility report as Browser Studio.
6. Expand parity tests only when both runtime implementations pass the same fixture set.
