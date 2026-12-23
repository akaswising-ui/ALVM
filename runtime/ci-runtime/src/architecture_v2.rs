//! ALVM 2.0 layered architecture registry and validation.
use serde_json::{json, Value as JsonValue};
use std::collections::{HashMap, HashSet};

const ARCHITECTURE_V2_JSON: &str = include_str!("../architecture/alvm-architecture-v2.json");
const REQUIRED_MODULES: [&str; 16] = [
    "AL.Core", "AL.System", "AL.Security", "AL.Data", "AL.Network", "AL.Cloud",
    "AL.Graphics", "AL.Game", "AL.Media", "AL.Mobile", "AL.Web", "AL.AI",
    "AL.Database", "AL.Robotics", "AL.VR", "AL.AR",
];
const REQUIRED_LAYERS: [&str; 7] = [
    "language", "compiler-toolchain", "intermediate-representation", "bytecode",
    "core-runtime", "module-ecosystem", "backend-layer",
];

pub fn architecture_v2_catalog() -> JsonValue {
    serde_json::from_str(ARCHITECTURE_V2_JSON)
        .expect("embedded ALVM 2.0 architecture registry must be valid JSON")
}

pub fn architecture_v2_modules() -> JsonValue {
    architecture_v2_catalog()["modules"].clone()
}

pub fn architecture_v2_backends() -> JsonValue {
    architecture_v2_catalog()["backends"].clone()
}

pub fn architecture_v2_module(name: &str) -> Option<JsonValue> {
    let requested = name.trim();
    if requested.is_empty() { return None; }
    architecture_v2_catalog()["modules"].as_array()?.iter().find(|module| {
        let full = module["name"].as_str().unwrap_or_default();
        full.eq_ignore_ascii_case(requested)
            || full.strip_prefix("AL.").unwrap_or(full).eq_ignore_ascii_case(requested)
    }).cloned()
}

pub fn architecture_v2_backend(name: &str) -> Option<JsonValue> {
    let requested = name.trim();
    if requested.is_empty() { return None; }
    architecture_v2_catalog()["backends"].as_array()?.iter().find(|backend| {
        backend["id"].as_str().is_some_and(|id| id.eq_ignore_ascii_case(requested))
            || backend["name"].as_str().is_some_and(|value| value.eq_ignore_ascii_case(requested))
    }).cloned()
}

pub fn validate_architecture_v2() -> Result<(), String> {
    let catalog: JsonValue = serde_json::from_str(ARCHITECTURE_V2_JSON)
        .map_err(|error| format!("Invalid ALVM 2.0 architecture JSON: {error}"))?;
    if catalog["schemaVersion"].as_u64() != Some(2) || catalog["architectureVersion"].as_str() != Some("2.0") {
        return Err("ALVM architecture registry must use schema version 2 and architecture version 2.0".into());
    }
    let pipeline = catalog["pipeline"].as_array().ok_or("ALVM 2.0 pipeline must be an array")?;
    if pipeline.len() != REQUIRED_LAYERS.len() { return Err("ALVM 2.0 must define exactly seven architecture layers".into()); }
    for (layer, expected) in pipeline.iter().zip(REQUIRED_LAYERS.iter()) {
        if layer["id"].as_str() != Some(*expected) { return Err(format!("Expected architecture layer {expected}")); }
    }
    let modules = catalog["modules"].as_array().ok_or("ALVM 2.0 modules must be an array")?;
    if modules.len() != REQUIRED_MODULES.len() { return Err(format!("ALVM 2.0 must define exactly {} modules", REQUIRED_MODULES.len())); }
    for required in REQUIRED_MODULES {
        if modules.iter().filter(|module| module["name"].as_str() == Some(required)).count() != 1 {
            return Err(format!("Module {required} must be registered exactly once"));
        }
    }
    let backends = catalog["backends"].as_array().ok_or("ALVM 2.0 backends must be an array")?;
    let module_names: HashSet<&str> = modules.iter()
        .filter_map(|module| module["name"].as_str())
        .collect();
    let backend_ids: HashSet<&str> = backends.iter()
        .filter_map(|backend| backend["id"].as_str())
        .collect();
    for module in modules {
        let name = module["name"].as_str().ok_or("Every module requires a name")?;
        let status = module["status"].as_str().ok_or("Every module requires a status")?;
        if !matches!(status, "implemented" | "partial" | "planned") { return Err(format!("{name} has invalid status {status}")); }
        if !module["currentImplementation"].is_array() || !module["plannedCapabilities"].is_array()
            || !module["backends"].is_array() || !module["dependencies"].is_array() {
            return Err(format!("{name} is missing required module metadata"));
        }
        if status == "planned" && !module["currentImplementation"].as_array().is_some_and(|items| items.is_empty()) {
            return Err(format!("{name} cannot claim implementation while marked planned"));
        }
        let dependencies = module["dependencies"].as_array().ok_or(format!("{name} dependencies must be an array"))?;
        for dependency in dependencies {
            let dependency = dependency.as_str().ok_or(format!("{name} has a non-string dependency"))?;
            if dependency == name { return Err(format!("{name} cannot depend on itself")); }
            if !module_names.contains(dependency) { return Err(format!("{name} references unknown module dependency {dependency}")); }
        }
        let module_backends = module["backends"].as_array().ok_or(format!("{name} backends must be an array"))?;
        for backend in module_backends {
            let backend = backend.as_str().ok_or(format!("{name} has a non-string backend reference"))?;
            if !backend_ids.contains(backend) { return Err(format!("{name} references unknown backend {backend}")); }
        }
    }
    // Validate the dependency graph with a depth-first traversal; gray nodes indicate cycles.
    fn visit<'a>(
        name: &'a str,
        modules: &'a [JsonValue],
        states: &mut HashMap<&'a str, u8>,
    ) -> Result<(), String> {
        match states.get(name).copied().unwrap_or(0) {
            1 => return Err(format!("Cyclic module dependency detected at {name}")),
            2 => return Ok(()),
            _ => {}
        }
        states.insert(name, 1);
        let module = modules.iter().find(|module| module["name"].as_str() == Some(name))
            .ok_or_else(|| format!("Unknown module in dependency graph: {name}"))?;
        for dependency in module["dependencies"].as_array().into_iter().flatten() {
            let dependency = dependency.as_str().ok_or_else(|| format!("{name} has an invalid dependency"))?;
            visit(dependency, modules, states)?;
        }
        states.insert(name, 2);
        Ok(())
    }
    let mut states = HashMap::new();
    for name in module_names.iter().copied() { visit(name, modules, &mut states)?; }
    for required in ["cpu", "gpu", "android", "desktop", "web", "ai-compute"] {
        if backends.iter().filter(|backend| backend["id"].as_str() == Some(required)).count() != 1 {
            return Err(format!("Backend {required} must be registered exactly once"));
        }
    }
    for backend in backends {
        if !matches!(backend["status"].as_str(), Some("implemented" | "partial" | "planned")) {
            return Err("Every backend must have a valid implementation status".into());
        }
        if !backend["targets"].is_array() { return Err("Every backend must declare target platforms".into()); }
    }
    if catalog["applicationTargets"].as_array().is_none() || catalog["architectureRules"].as_array().is_none() {
        return Err("ALVM 2.0 must declare application targets and architecture rules".into());
    }
    Ok(())
}

pub fn architecture_v2_summary() -> JsonValue {
    let catalog = architecture_v2_catalog();
    let modules = catalog["modules"].as_array().cloned().unwrap_or_default();
    let count = |status: &str| modules.iter().filter(|module| module["status"].as_str() == Some(status)).count();
    json!({
        "architecture": catalog["architecture"],
        "architectureVersion": catalog["architectureVersion"],
        "pipeline": catalog["pipeline"],
        "moduleCount": modules.len(),
        "implementedModules": count("implemented"),
        "partialModules": count("partial"),
        "plannedModules": count("planned"),
        "modules": modules,
        "backends": catalog["backends"],
        "applicationTargets": catalog["applicationTargets"],
        "architectureRules": catalog["architectureRules"]
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn v2_registry_is_valid_and_contains_all_modules() {
        validate_architecture_v2().expect("ALVM 2.0 registry should validate");
        assert_eq!(architecture_v2_modules().as_array().unwrap().len(), 16);
    }

    #[test]
    fn module_lookup_accepts_full_and_short_names() {
        assert!(architecture_v2_module("AL.Graphics").is_some());
        assert!(architecture_v2_module("Graphics").is_some());
        assert!(architecture_v2_module("missing").is_none());
    }

    #[test]
    fn backend_lookup_is_case_insensitive() {
        assert!(architecture_v2_backend("GPU").is_some());
        assert!(architecture_v2_backend("ai-compute").is_some());
        assert!(architecture_v2_backend("unknown").is_none());
    }
}
