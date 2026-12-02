//! YAMALS 1.0 package validation. No extraction, native loading, or script execution.
use semver::{Version, VersionReq};
use serde::Deserialize;
use sha2::{Digest, Sha256};
use std::collections::{BTreeMap, BTreeSet};
use std::io::{Cursor, Read};
use std::slice;
use zip::ZipArchive;

const MAX_ARCHIVE: usize = 32 * 1024 * 1024;
const MAX_ENTRIES: usize = 4096;
const MAX_EXPANDED: u64 = 64 * 1024 * 1024;
const MAX_FILE: u64 = 16 * 1024 * 1024;
const MAX_MANIFEST: u64 = 128 * 1024;
const MAX_RATIO: u64 = 200;

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Manifest {
    format: String, format_version: String, id: String, name: String, version: String,
    engine: EngineRange, api: ApiRange, scope: String,
    #[serde(default)] modules: Vec<Module>,
    #[serde(default)] dependencies: Vec<Dependency>,
    #[serde(default)] conflicts: Vec<String>,
    #[serde(default)] load_after: Vec<String>,
    #[serde(default)] capabilities: Vec<String>,
    #[serde(default)] permissions: Vec<String>,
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
        return Err("Paquete vacío o mayor de 32 MiB.".into());
    }
    let mut zip = ZipArchive::new(Cursor::new(bytes))
        .map_err(|_| "El archivo no es un ZIP válido.".to_string())?;
    if zip.len() == 0 || zip.len() > MAX_ENTRIES {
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
        if entry.unix_mode().map(|m| m & 0o170000 == 0o120000).unwrap_or(false) {
            return Err(format!("No se permiten enlaces simbólicos: {name}"));
        }
        if entry.is_dir() { continue; }
        let announced = entry.size();
        if announced > MAX_FILE { return Err(format!("Archivo demasiado grande: {name}")); }
        expanded = expanded.checked_add(announced)
            .ok_or_else(|| "Desbordamiento de tamaño expandido.".to_string())?;
        if expanded > MAX_EXPANDED { return Err("El paquete expandido supera 64 MiB.".into()); }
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
            if data.len() as u64 != announced { return Err("Tamaño del manifiesto inconsistente.".into()); }
            manifest_bytes = Some(data);
        } else {
            files.insert(name.clone());
            let mut total = 0u64;
            let mut buffer = [0u8; 8192];
            loop {
                let count = entry.read(&mut buffer).map_err(|_| format!("No se pudo descomprimir {name}."))?;
                if count == 0 { break; }
                total = total.checked_add(count as u64).ok_or_else(|| "Desbordamiento al leer recurso.".to_string())?;
                if total > announced || total > MAX_FILE { return Err(format!("Tamaño real excesivo: {name}")); }
            }
            if total != announced { return Err(format!("Tamaño ZIP inconsistente: {name}")); }
        }
    }

    let raw = manifest_bytes.ok_or_else(|| "Falta manifest.json.".to_string())?;
    let manifest: Manifest = serde_json::from_slice(&raw).map_err(|e| format!("Manifiesto inválido: {e}"))?;
    validate_manifest(&manifest)?;
    let declared: BTreeSet<String> = manifest.files.keys().cloned().collect();
    if declared != files { return Err("El índice files no coincide con el ZIP.".into()); }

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
            total += count as u64;
            if total > record.size || total > MAX_FILE { return Err(format!("Recurso fuera de presupuesto: {path}")); }
            hash.update(&buffer[..count]);
        }
        if total != record.size || format!("{:x}", hash.finalize()) != record.sha256 {
            return Err(format!("Hash o tamaño incorrecto: {path}"));
        }
    }
    Ok(())
}

fn validate_manifest(m: &Manifest) -> Result<(), String> {
    if m.format != "YAMALS" || m.format_version != "1.0" {
        return Err("Se requiere YAMALS 1.0.".into());
    }
    if !valid_id(&m.id) || m.name.trim().is_empty() || m.name.len() > 128 {
        return Err("ID o nombre de mod inválido.".into());
    }
    Version::parse(&m.version).map_err(|_| "Versión SemVer inválida.".to_string())?;
    let min = Version::parse(&m.engine.min).map_err(|_| "engine.min inválido.".to_string())?;
    let max = Version::parse(&m.engine.max).map_err(|_| "engine.max inválido.".to_string())?;
    if min > max || m.api.min == 0 || m.api.min > m.api.max { return Err("Rango engine/API inválido.".into()); }
    if m.scope != "world" && m.scope != "global" { return Err("scope debe ser world o global.".into()); }
    for optional_text in [&m.author, &m.description, &m.license] {
        if optional_text.as_ref().map(|v| v.len() > 512).unwrap_or(false) {
            return Err("Metadato de autor/descripción/licencia demasiado largo.".into());
        }
    }

    let mut deps = BTreeSet::new();
    for d in &m.dependencies {
        if !valid_id(&d.id) || d.id == m.id || !deps.insert(d.id.clone()) {
            return Err("Dependencia duplicada, inválida o autorreferente.".into());
        }
        VersionReq::parse(&d.version).map_err(|_| format!("Rango de {} inválido.", d.id))?;
        let _optional = d.optional;
    }
    for id in m.conflicts.iter().chain(m.load_after.iter()) {
        if !valid_id(id) || id == &m.id { return Err("ID de conflicto/orden inválido.".into()); }
    }
    const MODULES: &[&str] = &["data", "assets", "localization"];
    for module in &m.modules {
        if !MODULES.contains(&module.kind.as_str()) || !safe_module_path(&module.path) {
            return Err("Módulo o ruta no permitidos.".into());
        }
    }
    const CAPS: &[&str] = &["blocks","items","recipes","entities","biomes","structures","textures","models","animations","sounds","ui","loot","progression","fluids","particles"];
    let mut caps = BTreeSet::new();
    for cap in &m.capabilities {
        if !CAPS.contains(&cap.as_str()) || !caps.insert(cap) { return Err(format!("Capability desconocida o duplicada: {cap}")); }
    }
    if !m.permissions.is_empty() { return Err("YAMALS 1.0 no habilita scripts ni permisos de ejecución.".into()); }
    for path in m.files.keys() {
        let supported_root = ["data/", "assets/", "locales/"].iter().any(|root| path.starts_with(root));
        if !safe_path(path) || !supported_root || path == "manifest.json" || forbidden_executable(path) {
            return Err(format!("Ruta de recurso no permitida: {path}"));
        }
    }
    Ok(())
}
fn valid_id(s: &str) -> bool {
    !s.is_empty() && s.len() <= 64 && s.as_bytes()[0].is_ascii_lowercase()
        && s.bytes().all(|c| c.is_ascii_lowercase() || c.is_ascii_digit() || b"_.-".contains(&c))
}
fn safe_path(s: &str) -> bool {
    !s.is_empty() && s.len() <= 240 && s.is_ascii() && !s.starts_with('/')
        && !s.contains('\\') && !s.contains(':') && !s.contains('\0') && !s.contains("//")
        && s.split('/').all(|p| !p.is_empty() && p != "." && p != "..")
}
fn safe_module_path(s: &str) -> bool {
    s.ends_with('/') && safe_path(s.trim_end_matches('/'))
        && ["data/","assets/","locales/"].iter().any(|p| s.starts_with(p))
}
fn forbidden_executable(path: &str) -> bool {
    let p = path.to_ascii_lowercase();
    [".so",".dll",".dylib",".exe",".dex",".jar",".class",".apk",".wasm"].iter().any(|s| p.ends_with(s))
}
fn valid_hash(s: &str) -> bool {
    s.len() == 64 && s.bytes().all(|c| c.is_ascii_hexdigit() && !c.is_ascii_uppercase())
}

/// C ABI: 0 = valid, 1 = invalid package, 2 = invalid arguments.
#[no_mangle]
pub unsafe extern "C" fn minefade_yamals_validate_package(
    data: *const u8, length: usize, error_buffer: *mut u8, error_capacity: usize,
) -> u32 {
    if data.is_null() || length == 0 || length > MAX_ARCHIVE { return 2; }
    let bytes = unsafe { slice::from_raw_parts(data, length) };
    match validate_package(bytes) {
        Ok(()) => {
            if !error_buffer.is_null() && error_capacity > 0 { unsafe { *error_buffer = 0; } }
            0
        }
        Err(message) => {
            if !error_buffer.is_null() && error_capacity > 0 {
                let out = unsafe { slice::from_raw_parts_mut(error_buffer, error_capacity) };
                let n = message.len().min(error_capacity.saturating_sub(1));
                out[..n].copy_from_slice(&message.as_bytes()[..n]);
                out[n] = 0;
            }
            1
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn rejects_traversal_and_ambiguous_paths() {
        for p in ["../secret","data/../../secret","/absolute","C:/drive","a\\b","a//b"] {
            assert!(!safe_path(p), "accepted {p}");
        }
        assert!(safe_path("data/items/ore.json"));
    }
    #[test]
    fn rejects_executable_payloads() {
        for p in ["assets/lib.so","assets/code.jar","scripts/main.wasm"] { assert!(forbidden_executable(p)); }
        assert!(!forbidden_executable("assets/textures/ore.png"));
    }
    fn make_package(payload: &[u8], hash_override: Option<String>) -> Vec<u8> {
        use std::io::Write;
        use zip::write::SimpleFileOptions;
        let hash = hash_override.unwrap_or_else(|| format!("{:x}", Sha256::digest(payload)));
        let manifest = format!(
            r#"{{"format":"YAMALS","format_version":"1.0","id":"sample","name":"Sample","version":"1.0.0","engine":{{"min":"2.4.6","max":"2.9.99"}},"api":{{"min":1,"max":1}},"scope":"world","modules":[{{"type":"data","path":"data/"}}],"dependencies":[],"conflicts":[],"load_after":[],"capabilities":["items"],"permissions":[],"files":{{"data/item.json":{{"size":{},"sha256":"{}"}}}}}}"#,
            payload.len(), hash
        );
        let mut writer = zip::ZipWriter::new(Cursor::new(Vec::new()));
        writer.start_file("manifest.json", SimpleFileOptions::default()).unwrap();
        writer.write_all(manifest.as_bytes()).unwrap();
        writer.start_file("data/item.json", SimpleFileOptions::default()).unwrap();
        writer.write_all(payload).unwrap();
        writer.finish().unwrap().into_inner()
    }

    #[test]
    fn accepts_a_valid_yamals_package() {
        let package = make_package(br#"{"id":"sample:item"}"#, None);
        assert!(validate_package(&package).is_ok());
    }

    #[test]
    fn rejects_a_package_with_a_wrong_file_hash() {
        let package = make_package(b"payload", Some("0".repeat(64)));
        assert!(validate_package(&package).unwrap_err().contains("Hash"));
    }

    #[test]
    fn rejects_zip_slip_before_manifest_processing() {
        use std::io::Write;
        use zip::write::SimpleFileOptions;
        let mut writer = zip::ZipWriter::new(Cursor::new(Vec::new()));
        writer.start_file("../escape.txt", SimpleFileOptions::default()).unwrap();
        writer.write_all(b"no").unwrap();
        let package = writer.finish().unwrap().into_inner();
        assert!(validate_package(&package).unwrap_err().contains("Ruta insegura"));
    }

    #[test]
    fn validates_ids_and_hashes() {
        assert!(valid_id("crystals"));
        assert!(!valid_id("../crystals"));
        assert!(!valid_id("UpperCase"));
        assert!(valid_hash(&"a".repeat(64)));
        assert!(!valid_hash(&"A".repeat(64)));
    }
}
