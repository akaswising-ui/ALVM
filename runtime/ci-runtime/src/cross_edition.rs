//! Cross-edition compatibility inspection for canonical ALRM .room v10 files.
//!
//! This module reports unsupported host instructions instead of rewriting or
//! deleting them. The Browser Edition converter implements the matching
//! portable scalar instruction subset.

use super::*;

const BROWSER_PORTABLE_OPS: &[u8] = &[
    PUSH_INT, PUSH_STRING, PUSH_BOOL, LOAD, STORE, ADD, SUB, MUL, DIV, MOD,
    NEG, NOT, EQ, NE, LT, GT, LE, GE, AND, OR, JUMP, JUMP_FALSE, PRINT, HALT,
    PUSH_FLOAT, PUSH_DOUBLE,
];

/// Validate a native .room v10 file and return a target-specific compatibility report.
///
/// target must be either "browser" or "native". This function never mutates
/// the supplied bytes and never removes unsupported instructions.
pub fn analyze_cross_edition_room_bytes(data: &[u8], target: &str) -> RtResult<JsonValue> {
    let target = target.trim().to_ascii_lowercase();
    if target != "browser" && target != "native" {
        return error("Cross-edition target must be 'browser' or 'native'");
    }

    let program = read_room_bytes(data)?;
    verify(&program)?;

    let mut unsupported = Vec::<JsonValue>::new();
    let mut portable_instruction_count = 0usize;

    if target == "browser" {
        if !program.classes.is_empty() {
            unsupported.push(json!({
                "kind": "class-model",
                "message": "Native classes, fields and inheritance are not supported by the current Browser runtime subset."
            }));
        }
        if program.functions.len() != 1 {
            unsupported.push(json!({
                "kind": "function-model",
                "message": "The current Browser converter requires one global main function; helper functions need the shared linker."
            }));
        }

        for function in &program.functions {
            if function.owner_class_id != -1 {
                unsupported.push(json!({
                    "kind": "method",
                    "function": function.name,
                    "message": "Instance and static class methods are not supported by the current Browser runtime subset."
                }));
            }
            for (pc, instruction) in function.code.iter().enumerate() {
                if BROWSER_PORTABLE_OPS.contains(&instruction.op) {
                    portable_instruction_count += 1;
                } else {
                    let label = match instruction.op {
                        POP => "POP",
                        NEW_ARRAY => "NEW_ARRAY",
                        ARRAY_GET => "ARRAY_GET",
                        ARRAY_SET => "ARRAY_SET",
                        ARRAY_LENGTH => "ARRAY_LENGTH",
                        CALL => "CALL",
                        RET => "RET",
                        NEW_OBJECT => "NEW_OBJECT",
                        GET_FIELD => "GET_FIELD",
                        SET_FIELD => "SET_FIELD",
                        DUP => "DUP",
                        NEW_ARRAY_SIZED => "NEW_ARRAY_SIZED",
                        UI_CALL => "UI_CALL",
                        PUSH_FLOAT => "PUSH_FLOAT",
                        PUSH_DOUBLE => "PUSH_DOUBLE",
                        _ => "UNKNOWN",
                    };
                    unsupported.push(json!({
                        "kind": "opcode",
                        "function": function.name,
                        "instruction": pc,
                        "opcode": instruction.op,
                        "name": label,
                        "api": if instruction.op == UI_CALL { instruction.text.clone() } else { String::new() },
                        "message": format!("{label} is not in the current Browser portable instruction subset.")
                    }));
                }
            }
        }
    } else {
        for function in &program.functions {
            for (pc, instruction) in function.code.iter().enumerate() {
                if instruction.op == UI_CALL && !instruction.text.starts_with("AL.") {
                    unsupported.push(json!({
                        "kind": "host-api",
                        "function": function.name,
                        "instruction": pc,
                        "api": instruction.text,
                        "message": "This host API is not a native AL module call and has no registered Native adapter."
                    }));
                } else {
                    portable_instruction_count += 1;
                }
            }
        }
    }

    let compatible = unsupported.is_empty();
    Ok(json!({
        "ok": true,
        "format": "ALRM",
        "roomFormatVersion": ROOM_FORMAT_VERSION,
        "sourceEdition": "native-or-canonical",
        "targetEdition": target,
        "compatible": compatible,
        "classCount": program.classes.len(),
        "functionCount": program.functions.len(),
        "instructionCount": program.functions.iter().map(|function| function.code.len()).sum::<usize>(),
        "portableInstructionCount": portable_instruction_count,
        "unsupported": unsupported,
        "originalPreserved": true,
        "conversionPolicy": "No unsupported instruction or dependent code is silently removed."
    }))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn make_room(code: &[(u8, i64, &str)]) -> Vec<u8> {
        let mut bytes = b"ALRM".to_vec();
        bytes.extend_from_slice(&ROOM_FORMAT_VERSION.to_le_bytes());
        bytes.extend_from_slice(&0u32.to_le_bytes());
        bytes.extend_from_slice(&1u32.to_le_bytes());

        let push_string = |value: &str, output: &mut Vec<u8>| {
            output.extend_from_slice(&(value.len() as u32).to_le_bytes());
            output.extend_from_slice(value.as_bytes());
        };

        push_string("main", &mut bytes);
        bytes.extend_from_slice(&(-1i32).to_le_bytes());
        bytes.extend_from_slice(&TYPE_VOID.to_le_bytes());
        bytes.extend_from_slice(&0u32.to_le_bytes());
        bytes.extend_from_slice(&0u32.to_le_bytes());
        bytes.extend_from_slice(&(code.len() as u32).to_le_bytes());
        for (op, arg, text) in code {
            bytes.push(*op);
            bytes.extend_from_slice(&arg.to_le_bytes());
            push_string(text, &mut bytes);
        }
        bytes
    }

    #[test]
    fn reports_scalar_room_as_browser_compatible() {
        let bytes = make_room(&[
            (PUSH_INT, 20, ""),
            (PUSH_INT, 22, ""),
            (ADD, 0, ""),
            (PRINT, 0, ""),
            (HALT, 0, ""),
        ]);
        let report = analyze_cross_edition_room_bytes(&bytes, "browser").unwrap();
        assert_eq!(report["compatible"], true);
        assert_eq!(report["portableInstructionCount"], 5);
    }

    #[test]
    fn reports_native_host_calls_without_deleting_them() {
        let bytes = make_room(&[
            (PUSH_STRING, 0, "data.txt"),
            (UI_CALL, 1, "AL.Files.readText"),
            (PRINT, 0, ""),
            (HALT, 0, ""),
        ]);
        let report = analyze_cross_edition_room_bytes(&bytes, "browser").unwrap();
        assert_eq!(report["compatible"], false);
        assert_eq!(report["originalPreserved"], true);
        assert!(report["unsupported"].as_array().unwrap().iter().any(|item| item["name"] == "UI_CALL"));
    }

    #[test]
    fn rejects_unknown_target() {
        let bytes = make_room(&[(HALT, 0, "")]);
        assert!(analyze_cross_edition_room_bytes(&bytes, "web").is_err());
    }
    #[test]
    fn rejects_jump_target_past_function_end() {
        let bytes = make_room(&[
            (JUMP, 2, ""),
            (HALT, 0, ""),
        ]);
        assert!(analyze_cross_edition_room_bytes(&bytes, "browser").is_err());
    }

    #[test]
    fn rejects_jump_target_equal_to_instruction_count() {
        let bytes = make_room(&[
            (PUSH_BOOL, 1, ""),
            (JUMP_FALSE, 3, ""),
            (HALT, 0, ""),
        ]);
        assert!(analyze_cross_edition_room_bytes(&bytes, "browser").is_err());
    }

    #[test]
    fn reports_foreign_host_calls_as_unsupported_for_native_target() {
        let bytes = make_room(&[
            (PUSH_STRING, 0, "document.title"),
            (UI_CALL, 1, "browser.DOM.setTitle"),
            (HALT, 0, ""),
        ]);
        let report = analyze_cross_edition_room_bytes(&bytes, "native").unwrap();
        assert_eq!(report["compatible"], false);
        assert_eq!(report["originalPreserved"], true);
        assert!(report["unsupported"].as_array().unwrap().iter().any(
            |item| item["kind"] == "host-api" && item["api"] == "browser.DOM.setTitle"
        ));
    }

    #[test]
    fn analysis_never_mutates_the_input_room_bytes() {
        let bytes = make_room(&[
            (PUSH_INT, 7, ""),
            (PRINT, 0, ""),
            (HALT, 0, ""),
        ]);
        let original = bytes.clone();
        let _ = analyze_cross_edition_room_bytes(&bytes, "browser").unwrap();
        assert_eq!(bytes, original);
    }

}
