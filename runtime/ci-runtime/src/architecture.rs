//! Machine-readable ALVM architecture registry.
//!
//! The JSON registry is embedded at build time so the runtime, CLI and CI inspect
//! the same module map as the architecture documentation.

use serde_json::{json, Value as JsonValue};

const ARCHITECTURE_JSON: &str =
    include_str!("../architecture/alvm-architecture.json");

const REQUIRED_MODULES: [&str; 9] = [
    "AL.Graphics",
    "AL.Network",
    "AL.AI",
    "AL.Game",
    "AL.Web",
    "AL.Data",
    "AL.Mobile",
    "AL.System",
    "AL.Media",
];

pub fn architecture_catalog() -> JsonValue {
    serde_json::from_str(ARCHITECTURE_JSON)
        .expect("embedded ALVM architecture registry must be valid JSON")
}

pub fn architecture_modules() -> JsonValue {
    architecture_catalog()["modules"].clone()
}

pub fn architecture_module(name: &str) -> Option<JsonValue> {
    let requested = name.trim();
    if requested.is_empty() {
        return None;
    }

    architecture_catalog()["modules"]
        .as_array()?
        .iter()
        .find(|module| {
            let module_name = module["name"].as_str().unwrap_or_default();
            let short_name = module_name.strip_prefix("AL.").unwrap_or(module_name);
            module_name.eq_ignore_ascii_case(requested)
                || short_name.eq_ignore_ascii_case(requested)
        })
        .cloned()
}

pub fn validate_architecture_catalog() -> Result<(), String> {
    let catalog: JsonValue = serde_json::from_str(ARCHITECTURE_JSON)
        .map_err(|error| format!("Invalid embedded ALVM architecture JSON: {error}"))?;

    if catalog["schemaVersion"].as_u64() != Some(1) {
        return Err("Unsupported ALVM architecture registry schema version".into());
    }
    if catalog["architecture"].as_str() != Some("ALVM") {
        return Err("Architecture registry identity must be ALVM".into());
    }

    let pipeline = catalog["pipeline"]
        .as_array()
        .ok_or_else(|| "Architecture pipeline must be an array".to_string())?;
    let expected_layers = ["language", "compiler", "intermediate-code", "runtime"];
    if pipeline.len() != expected_layers.len() {
        return Err("Architecture pipeline must contain exactly four core layers".into());
    }
    for (layer, expected_id) in pipeline.iter().zip(expected_layers.iter()) {
        if layer["id"].as_str() != Some(*expected_id) {
            return Err(format!("Architecture pipeline layer must be {expected_id}"));
        }
    }

    let modules = catalog["modules"]
        .as_array()
        .ok_or_else(|| "Architecture modules must be an array".to_string())?;
    if modules.len() != REQUIRED_MODULES.len() {
        return Err(format!(
            "Architecture registry must contain exactly {} domain modules",
            REQUIRED_MODULES.len()
        ));
    }

    for required in REQUIRED_MODULES {
        let matches = modules
            .iter()
            .filter(|module| module["name"].as_str() == Some(required))
            .count();
        if matches != 1 {
            return Err(format!(
                "Architecture registry must define {required} exactly once"
            ));
        }
    }

    for module in modules {
        let name = module["name"]
            .as_str()
            .ok_or_else(|| "Every architecture module must have a name".to_string())?;
        let status = module["status"]
            .as_str()
            .ok_or_else(|| format!("{name} must declare a status"))?;
        if !matches!(status, "implemented" | "partial" | "planned") {
            return Err(format!("{name} has an invalid status: {status}"));
        }
        if !module["currentImplementation"].is_array()
            || !module["plannedCapabilities"].is_array()
            || !module["backends"].is_array()
        {
            return Err(format!("{name} must declare current, planned and backend arrays"));
        }
        if status == "planned" && !module["currentImplementation"].as_array().unwrap().is_empty() {
            return Err(format!("{name} is planned and cannot claim current implementation"));
        }
    }

    let targets = catalog["platformTargets"]
        .as_array()
        .ok_or_else(|| "Platform targets must be an array".to_string())?;
    for required in ["CPU", "GPU", "Web/Server", "AI Hardware"] {
        if !targets.iter().any(|target| target["name"].as_str() == Some(required)) {
            return Err(format!("Missing platform target: {required}"));
        }
    }

    Ok(())
}

pub fn architecture_summary() -> JsonValue {
    let catalog = architecture_catalog();
    let modules = catalog["modules"].as_array().cloned().unwrap_or_default();
    let count_status = |status: &str| {
        modules
            .iter()
            .filter(|module| module["status"].as_str() == Some(status))
            .count()
    };

    json!({
        "architecture": catalog["architecture"],
        "architectureVersion": catalog["architectureVersion"],
        "schemaVersion": catalog["schemaVersion"],
        "pipeline": catalog["pipeline"],
        "moduleCount": modules.len(),
        "implementedModules": count_status("implemented"),
        "partialModules": count_status("partial"),
        "plannedModules": count_status("planned"),
        "modules": modules,
        "platformTargets": catalog["platformTargets"]
    })
}
