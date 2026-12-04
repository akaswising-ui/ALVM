#!/usr/bin/env python3
"""Fail CI when the Rust runtime, Android host and bytecode contract drift apart."""

from __future__ import annotations

import re
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]


def read(relative_path: str) -> str:
    path = ROOT / relative_path
    if not path.is_file():
        raise SystemExit(f"Missing version-contract file: {relative_path}")
    return path.read_text(encoding="utf-8")


def one(pattern: str, source: str, label: str) -> str:
    matches = re.findall(pattern, source, flags=re.MULTILINE)
    if len(matches) != 1:
        raise SystemExit(f"{label}: expected exactly one value, found {len(matches)}")
    return matches[0]


def require(condition: bool, message: str) -> None:
    if not condition:
        raise SystemExit(message)


cargo = read("runtime/ci-runtime/Cargo.toml")
runtime_source = read("runtime/ci-runtime/src/lib.rs")
cmake = read("app/src/main/cpp/CMakeLists.txt")
host = read("app/src/main/java/com/alvmstudio/CiRuntimeHost.java")
main_activity = read("app/src/main/java/com/alvmstudio/MainActivity.java")
gradle = read("app/build.gradle")
readme = read("README.md")
runtime_doc = read("docs/CI_RUNTIME.md")
language_spec = read("docs/LANGUAGE_SPEC.md")
roadmap = read("docs/ROADMAP.md")
release_scope = read("docs/V1.0.0_RELEASE_SCOPE.md")

runtime_version = one(r'^version\s*=\s*"([^"]+)"$', cargo, "Cargo runtime version")
bundled_version = one(
    r'^pub const BUNDLED_VERSION: &str = "([^"]+)";$',
    runtime_source,
    "Rust bundled runtime version",
)
cmake_version = one(r'CI_RUNTIME_VERSION=([0-9]+\.[0-9]+\.[0-9]+)', cmake, "CMake runtime version")
host_version = one(
    r'BUNDLED_VERSION\s*=\s*"([^"]+)"',
    host,
    "Android host bundled runtime version",
)
runtime_api = one(r'^pub const RUNTIME_API_VERSION: u32 = ([0-9]+);$', runtime_source, "Runtime API")
room_format = one(r'^pub const ROOM_FORMAT_VERSION: u32 = ([0-9]+);$', runtime_source, ".room format")

for label, value in (
    ("Cargo.toml", runtime_version),
    ("CMake", cmake_version),
    ("Android CiRuntimeHost", host_version),
):
    require(value == bundled_version, f"{label} runtime version {value} does not match Rust {bundled_version}")

require(runtime_api == "1", f"Unexpected runtime API version: {runtime_api}")
require(room_format == "10", f"Unexpected .room format version: {room_format}")
require('status.optString("bundled_version", "2.1.1")' in main_activity,
        "Android Runtime Manager bundled-version fallback must be 2.1.1")
require('status.optInt("room_format", 10)' in main_activity,
        "Android Runtime Manager .room fallback must be 10")
require(
    not any("runtimeVersion" in line and "1.0.0" in line for line in runtime_source.splitlines()),
    "Rust panic fallback still reports a hard-coded 1.0.0 runtime version",
)

app_version = one(r"^\s*versionName\s+'([^']+)'$", gradle, "Android app versionName")
app_code = one(r"^\s*versionCode\s+([0-9]+)$", gradle, "Android app versionCode")
require(f"current {app_version} development line" in readme,
        "README development version does not match app/build.gradle")
require(f"current {app_version} development line" in release_scope,
        "1.0.0 release scope baseline does not match app/build.gradle")

require(f"**{bundled_version}**" in runtime_doc,
        "CI Runtime documentation does not match the bundled Rust runtime")
require(".room v10" in readme and ".room v10" in runtime_doc,
        "README/CI Runtime documentation must describe .room v10")
require(".room v10" in language_spec and ".room v10" in roadmap,
        "Language specification and roadmap must describe .room v10")
require(".room v9" not in language_spec and ".room v9" not in roadmap,
        "A stale .room v9 pipeline reference remains in current documentation")

print(
    f"ALVM version contract OK: Rust CI Runtime {bundled_version} "
    f"(API {runtime_api}, .room v{room_format}); "
    f"ALVM Studio {app_version} (versionCode {app_code})."
)
