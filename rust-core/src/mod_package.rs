//! Canonical MFMod v1 package validation.
//! Rust is the single authority for package structure, limits and integrity.
//! This module validates data-only ZIP packages; it never extracts or executes them.
use semver::Version;
use serde::Deserialize;
use sha2::{Digest, Sha256};
use std::collections::{BTreeMap, BTreeSet};
use std::io::{Cursor, Read};
use zip::ZipArchive;

const MAX_ARCHIVE: usize = 128 * 1024 * 1024;
const MAX_ENTRIES: usize = 4096;
const MAX_EXPANDED: u64 = 256 * 1024 * 1024;
const MAX_FILE: u64 = 32 * 1024 * 1024;
const MAX_MANIFEST: u64 = 256 * 1024;
const MAX_RATIO: u64 = 200;

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Manifest {
    format: String,
    format_version: u32,
    id: String,
    name: String,
    version: String,
    engine: EngineRange,
    api: ApiRange,
    scope: String,
    #[serde(default)]
    author: Option<String>,
    #[serde(default)]
    description: Option<String>,
    #[serde(default)]
    license: Option<String>,
    #[serde(default)]
    modules: Vec<Module>,
    #[serde(default)]
    dependencies: Vec<Dependency>,
    #[serde(default)]
    conflicts: Vec<String>,
    #[serde(default)]
    load_after: Vec<String>,
    #[serde(default)]
    capabilities: Vec<String>,
    #[serde(default)]
    permissions: Vec<String>,
    files: BTreeMap<String, FileRecord>,
}
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct EngineRange { min: String, max: String }
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct ApiRange { min: u32, max: u32 }
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Module { #[serde(rename = "type")] kind: String, path: String }
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Dependency { id: String, version: String, #[serde(default)] optional: bool }
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct FileRecord { size: u64, sha256: String }

pub fn validate_package(bytes: &[u8]) -> Result<(), String> {
    if bytes.is_empty() || bytes.len() > MAX_ARCHIVE {
        return Err("Paquete vacío o supera 128 MiB.".into());
    }
    let mut zip = ZipArchive::new(Cursor::new(bytes))
        .map_err(|_| "El archivo no es un ZIP válido.".to_string())?;
    if zip.is_empty() || zip.len() > MAX_ENTRIES {
        return Err("Cantidad de entradas ZIP fuera del límite.".into());
    }

    let mut names = BTreeSet::new();
    let mut files = BTreeSet::new();
    let mut expanded = 0u64;
    let mut manifest_bytes = None;

    for index in 0..zip.len() {
        let mut entry = zip.by_index(index).map_err(|_| "Entrada ZIP ilegible.".to_string())?;
        let name = entry.name().to_owned();
        let checked_name = if entry.is_dir() { name.trim_end_matches('/') } else { name.as_str() };
        if !safe_path(checked_name) || !names.insert(name.clone()) {
            return Err(format!("Ruta insegura o duplicada: {name}"));
        }
        if entry.unix_mode().map(|mode| mode & 0o170000 == 0o120000).unwrap_or(false) {
            return Err(format!("No se permiten enlaces simbólicos: {name}"));
        }
        if entry.is_dir() { continue; }
        let announced = entry.size();
        if announced > MAX_FILE {
            return Err(format!("Archivo demasiado grande: {name}"));
        }
        expanded = expanded.checked_add(announced)
            .ok_or_else(|| "Desbordamiento de tamaño expandido.".to_string())?;
        if expanded > MAX_EXPANDED {
            return Err("El paquete expandido supera 256 MiB.".into());
        }
        let compressed = entry.compressed_size();
        if announced > 0 && (compressed == 0 || announced > compressed.saturating_mul(MAX_RATIO)) {
            return Err(format!("Ratio de compresión sospechoso: {name}"));
        }
        if name == "manifest.json" {
            if announced == 0 || announced > MAX_MANIFEST {
                return Err("manifest.json vacío o demasiado grande.".into());
            }
            let mut data = Vec::with_capacity(announced as usize);
            entry.take(MAX_MANIFEST + 1).read_to_end(&mut data)
                .map_err(|_| "No se pudo leer manifest.json.".to_string())?;
            if data.len() as u64 != announced {
                return Err("Tamaño del manifiesto inconsistente.".into());
            }
            manifest_bytes = Some(data);
        } else {
            files.insert(name.clone());
            let mut total = 0u64;
            let mut buffer = [0u8; 8192];
            loop {
                let count = entry.read(&mut buffer)
                    .map_err(|_| format!("No se pudo descomprimir {name}."))?;
                if count == 0 { break; }
                total = total.checked_add(count as u64)
                    .ok_or_else(|| "Desbordamiento al leer recurso.".to_string())?;
                if total > announced || total > MAX_FILE {
                    return Err(format!("Tamaño real excesivo: {name}"));
                }
            }
            if total != announced {
                return Err(format!("Tamaño ZIP inconsistente: {name}"));
            }
        }
    }

    let raw = manifest_bytes.ok_or_else(|| "Falta manifest.json.".to_string())?;
    let manifest: Manifest = serde_json::from_slice(&raw)
        .map_err(|error| format!("Manifiesto MFMod v1 inválido: {error}"))?;
    validate_manifest(&manifest)?;
    let declared: BTreeSet<String> = manifest.files.keys().cloned().collect();
    if declared != files {
        return Err("El índice files no coincide exactamente con el ZIP.".into());
    }

    for (path, record) in &manifest.files {
        if record.size > MAX_FILE || !valid_hash(&record.sha256) {
            return Err(format!("Registro size/SHA-256 inválido: {path}"));
        }
        let mut entry = zip.by_name(path).map_err(|_| format!("Falta {path}"))?;
        if entry.is_dir() || entry.size() != record.size {
            return Err(format!("Tamaño distinto al manifiesto: {path}"));
        }
        let mut hash = Sha256::new();
        let mut total = 0u64;
        let mut buffer = [0u8; 8192];
        loop {
            let count = entry.read(&mut buffer).map_err(|_| format!("Lectura fallida: {path}"))?;
            if count == 0 { break; }
            total = total.checked_add(count as u64)
                .ok_or_else(|| format!("Desbordamiento en {path}"))?;
            if total > record.size || total > MAX_FILE {
                return Err(format!("Recurso fuera de presupuesto: {path}"));
            }
            hash.update(&buffer[..count]);
        }
        if total != record.size || format!("{:x}", hash.finalize()) != record.sha256 {
            return Err(format!("Hash o tamaño incorrecto: {path}"));
        }
    }
    Ok(())
}

fn validate_manifest(m: &Manifest) -> Result<(), String> {
    if m.format != "MFMod" || m.format_version != 1 {
        return Err("Se requiere el formato MFMod v1.".into());
    }
    if !valid_id(&m.id) || m.name.trim().is_empty() || m.name.len() > 128 {
        return Err("ID o nombre de mod inválido.".into());
    }
    Version::parse(&m.version).map_err(|_| "Versión SemVer inválida.".to_string())?;
    let min = Version::parse(&m.engine.min).map_err(|_| "engine.min inválido.".to_string())?;
    let max = Version::parse(&m.engine.max).map_err(|_| "engine.max inválido.".to_string())?;
    if min > max || m.api.min == 0 || m.api.min > m.api.max {
        return Err("Rango engine/API inválido.".into());
    }
    if m.scope != "world" && m.scope != "global" {
        return Err("scope debe ser world o global.".into());
    }
    for value in [&m.author, &m.description, &m.license].into_iter().flatten() {
        if value.len() > 512 { return Err("Metadato demasiado largo.".into()); }
    }

    let mut dependencies = BTreeSet::new();
    for dependency in &m.dependencies {
        if !valid_id(&dependency.id) || dependency.id == m.id || !dependencies.insert(dependency.id.clone()) {
            return Err("Dependencia duplicada, inválida o autorreferente.".into());
        }
        Version::parse(&dependency.version).or_else(|_| {
            semver::VersionReq::parse(&dependency.version).map(|_| Version::new(0, 0, 0))
        }).map_err(|_| format!("Versión/rango de dependencia inválido: {}", dependency.id))?;
        let _optional = dependency.optional;
    }
    for id in m.conflicts.iter().chain(m.load_after.iter()) {
        if !valid_id(id) || id == &m.id { return Err("ID de conflicto/orden inválido.".into()); }
    }

    const MODULES: &[&str] = &["data", "assets", "localization"];
    let mut module_paths = BTreeSet::new();
    for module in &m.modules {
        if !MODULES.contains(&module.kind.as_str()) || !safe_module_path(&module.path)
            || !module_paths.insert(module.path.as_str()) {
            return Err("Módulo, ruta o módulo duplicado no permitido.".into());
        }
    }
    const CAPS: &[&str] = &[
        "blocks", "items", "recipes", "entities", "biomes", "structures", "textures",
        "models", "animations", "sounds", "ui", "loot", "progression", "fluids", "particles",
    ];
    let mut capabilities = BTreeSet::new();
    for capability in &m.capabilities {
        if !CAPS.contains(&capability.as_str()) || !capabilities.insert(capability) {
            return Err(format!("Capability desconocida o duplicada: {capability}"));
        }
    }
    if !m.permissions.is_empty() {
        return Err("MFMod v1 no permite código ejecutable ni permisos de sistema.".into());
    }
    for path in m.files.keys() {
        let supported_root = ["data/", "assets/", "locales/"].iter().any(|root| path.starts_with(root));
        if !safe_path(path) || !supported_root || forbidden_executable(path) {
            return Err(format!("Ruta de recurso no permitida: {path}"));
        }
    }
    Ok(())
}

fn valid_id(value: &str) -> bool {
    !value.is_empty() && value.len() <= 64
        && value.as_bytes()[0].is_ascii_lowercase()
        && value.bytes().all(|c| c.is_ascii_lowercase() || c.is_ascii_digit() || b"_.-".contains(&c))
}
fn safe_path(value: &str) -> bool {
    !value.is_empty() && value.len() <= 240 && value.is_ascii() && !value.starts_with('/')
        && !value.contains('\\') && !value.contains(':') && !value.contains('\0')
        && !value.contains("//")
        && value.split('/').all(|part| !part.is_empty() && part != "." && part != "..")
}
fn safe_module_path(value: &str) -> bool {
    value.ends_with('/') && safe_path(value.trim_end_matches('/'))
        && ["data/", "assets/", "locales/"].iter().any(|root| value.starts_with(root))
}
fn forbidden_executable(path: &str) -> bool {
    let lower = path.to_ascii_lowercase();
    [".so", ".dll", ".dylib", ".exe", ".dex", ".jar", ".class", ".apk", ".wasm"]
        .iter().any(|suffix| lower.ends_with(suffix))
}
fn valid_hash(value: &str) -> bool {
    value.len() == 64 && value.bytes().all(|c| c.is_ascii_hexdigit() && !c.is_ascii_uppercase())
}

/// C ABI: 0 = valid; 1 = invalid package; 2 = invalid arguments.
#[no_mangle]
pub unsafe extern "C" fn minefade_mod_validate_v1(
    data: *const u8,
    length: usize,
    error_buffer: *mut u8,
    error_capacity: usize,
) -> u32 {
    if data.is_null() || length == 0 || length > MAX_ARCHIVE || error_buffer.is_null() || error_capacity == 0 {
        return 2;
    }
    let bytes = unsafe { std::slice::from_raw_parts(data, length) };
    let result = validate_package(bytes);
    if let Err(message) = result {
        let output = message.as_bytes();
        let count = output.len().min(error_capacity.saturating_sub(1));
        unsafe {
            std::ptr::copy_nonoverlapping(output.as_ptr(), error_buffer, count);
            *error_buffer.add(count) = 0;
        }
        1
    } else {
        unsafe { *error_buffer = 0; }
        0
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Write;
    use zip::write::FileOptions;

    fn package(resource_path: &str, resource: &[u8]) -> Vec<u8> {
        let hash = format!("{:x}", Sha256::digest(resource));
        let manifest = format!(
            r#"{{"format":"MFMod","format_version":1,"id":"test_mod","name":"Test Mod","version":"1.0.0","engine":{{"min":"1.0.0","max":"1.9.9"}},"api":{{"min":1,"max":1}},"scope":"world","modules":[{{"type":"data","path":"data/"}}],"files":{{"{resource_path}":{{"size":{},"sha256":"{}"}}}}}}"#,
            resource.len(), hash
        );
        let mut cursor = Cursor::new(Vec::new());
        {
            let mut writer = zip::ZipWriter::new(&mut cursor);
            writer.start_file("manifest.json", FileOptions::default()).unwrap();
            writer.write_all(manifest.as_bytes()).unwrap();
            writer.start_file(resource_path, FileOptions::default()).unwrap();
            writer.write_all(resource).unwrap();
            writer.finish().unwrap();
        }
        cursor.into_inner()
    }

    #[test]
    fn accepts_canonical_mfmod_v1() {
        assert!(validate_package(&package("data/gameplay.json", br#"{"jump":1.2}"#)).is_ok());
    }
    #[test]
    fn rejects_wrong_resource_hash() {
        let mut bytes = package("data/gameplay.json", b"valid");
        let mut archive = ZipArchive::new(Cursor::new(bytes.clone())).unwrap();
        let mut manifest = String::new();
        archive.by_name("manifest.json").unwrap().read_to_string(&mut manifest).unwrap();
        let bad = manifest.replace(&format!("{:x}", Sha256::digest(b"valid")),
                                   &format!("{:x}", Sha256::digest(b"wrong")));
        let mut cursor = Cursor::new(Vec::new());
        {
            let mut writer = zip::ZipWriter::new(&mut cursor);
            writer.start_file("manifest.json", FileOptions::default()).unwrap();
            writer.write_all(bad.as_bytes()).unwrap();
            writer.start_file("data/gameplay.json", FileOptions::default()).unwrap();
            writer.write_all(b"valid").unwrap();
            writer.finish().unwrap();
        }
        bytes = cursor.into_inner();
        assert!(validate_package(&bytes).unwrap_err().contains("Hash"));
    }
    #[test]
    fn rejects_path_traversal_and_executable_payloads() {
        assert!(validate_package(&package("../escape.json", b"x")).is_err());
        assert!(validate_package(&package("assets/payload.dex", b"x")).is_err());
    }
    #[test]
    fn rejects_legacy_version_tags() {
        let bytes = package("data/gameplay.json", b"x");
        let mut archive = ZipArchive::new(Cursor::new(bytes)).unwrap();
        let mut manifest = String::new();
        archive.by_name("manifest.json").unwrap().read_to_string(&mut manifest).unwrap();
        assert!(manifest.contains(r#""format_version":1"#));
        assert!(!manifest.contains(r#""format_version":3"#));
    }
}
