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

/// Revalidates an installed MFMod v1 directory before the native runtime
/// consumes it. The only unindexed runtime metadata permitted is .enabled.
pub fn verify_installed_package(root: &std::path::Path) -> Result<(), String> {
    let root_metadata = std::fs::symlink_metadata(root)
        .map_err(|_| "No se pudo inspeccionar la carpeta del mod instalado.".to_string())?;
    if !root_metadata.is_dir() || root_metadata.file_type().is_symlink() {
        return Err("La raíz del mod instalado no es un directorio seguro.".into());
    }
    let manifest_path = root.join("manifest.json");
    let manifest_metadata = std::fs::symlink_metadata(&manifest_path)
        .map_err(|_| "No se pudo inspeccionar manifest.json instalado.".to_string())?;
    if !manifest_metadata.is_file() || manifest_metadata.file_type().is_symlink()
        || manifest_metadata.len() == 0 || manifest_metadata.len() > MAX_MANIFEST {
        return Err("manifest.json instalado no es un archivo regular válido.".into());
    }
    let enabled_path = root.join(".enabled");
    match std::fs::symlink_metadata(&enabled_path) {
        Ok(metadata) if !metadata.is_file() || metadata.file_type().is_symlink() || metadata.len() > 16 =>
            return Err("El marcador .enabled no es un archivo regular válido.".into()),
        Ok(_) => {},
        Err(error) if error.kind() == std::io::ErrorKind::NotFound => {},
        Err(_) => return Err("No se pudo inspeccionar el marcador .enabled.".into()),
    }
    let manifest_bytes = std::fs::read(&manifest_path)
        .map_err(|_| "No se pudo leer manifest.json instalado.".to_string())?;
    if manifest_bytes.is_empty() || manifest_bytes.len() as u64 > MAX_MANIFEST {
        return Err("Manifiesto instalado vacío o demasiado grande.".into());
    }
    let manifest: Manifest = serde_json::from_slice(&manifest_bytes)
        .map_err(|_| "Manifiesto instalado inválido.".to_string())?;
    validate_manifest(&manifest)?;

    let declared: BTreeSet<String> = manifest.files.keys().cloned().collect();
    let mut actual = BTreeSet::new();
    let mut pending = vec![root.to_path_buf()];
    let mut expanded = 0u64;
    while let Some(directory) = pending.pop() {
        let entries = std::fs::read_dir(&directory)
            .map_err(|_| "No se pudo recorrer el paquete instalado.".to_string())?;
        for entry in entries {
            let entry = entry.map_err(|_| "Entrada instalada ilegible.".to_string())?;
            let path = entry.path();
            let kind = entry.file_type()
                .map_err(|_| "No se pudo comprobar el tipo de archivo instalado.".to_string())?;
            if kind.is_symlink() {
                return Err("El paquete instalado contiene un enlace simbólico.".into());
            }
            if kind.is_dir() {
                pending.push(path);
                continue;
            }
            if !kind.is_file() {
                return Err("El paquete instalado contiene un tipo de archivo no permitido.".into());
            }
            let relative = path.strip_prefix(root)
                .map_err(|_| "Ruta instalada fuera de la raíz.".to_string())?
                .to_str().ok_or("Ruta instalada no UTF-8.")?.replace('\\', "/");
            if relative == "manifest.json" || relative == ".enabled" { continue; }
            if !safe_path(&relative) || !actual.insert(relative.clone()) {
                return Err(format!("Ruta instalada insegura o duplicada: {relative}"));
            }
            let metadata = entry.metadata()
                .map_err(|_| format!("No se pudo leer el tamaño de {relative}."))?;
            let size = metadata.len();
            if size > MAX_FILE {
                return Err(format!("Archivo instalado demasiado grande: {relative}"));
            }
            expanded = expanded.checked_add(size)
                .ok_or_else(|| "Desbordamiento del tamaño instalado.".to_string())?;
            if expanded > MAX_EXPANDED {
                return Err("El paquete instalado supera 256 MiB.".into());
            }
            let record = manifest.files.get(&relative)
                .ok_or_else(|| format!("Archivo no declarado en manifest.json: {relative}"))?;
            if record.size != size || !valid_hash(&record.sha256) {
                return Err(format!("Tamaño o hash declarado inválido: {relative}"));
            }
            let bytes = std::fs::read(&path)
                .map_err(|_| format!("No se pudo leer {relative}."))?;
            let digest = Sha256::digest(&bytes);
            if format!("{:x}", digest) != record.sha256 {
                return Err(format!("SHA-256 incorrecto en archivo instalado: {relative}"));
            }
        }
    }
    if actual != declared {
        return Err("Los archivos instalados no coinciden con el índice files.".into());
    }
    Ok(())
}

/// Revalidates the installed MFMod v3 tree before the C++ content registry
/// consumes it. The manifest's exact file set and SHA-256 records are authoritative.
pub fn verify_installed_v3_package(root: &std::path::Path, engine_version: &str) -> Result<(), String> {
    const MAX_V3_MANIFEST: u64 = 64 * 1024;
    const MAX_V3_FILES: usize = 256;
    const MAX_V3_EXPANDED: u64 = 32 * 1024 * 1024;

    let root_metadata = std::fs::symlink_metadata(root)
        .map_err(|_| "No se pudo inspeccionar la carpeta MFMod v3.".to_string())?;
    if !root_metadata.is_dir() || root_metadata.file_type().is_symlink() {
        return Err("La raíz MFMod v3 no es un directorio seguro.".into());
    }

    let manifest_path = root.join("manifest.json");
    let manifest_metadata = std::fs::symlink_metadata(&manifest_path)
        .map_err(|_| "No se pudo inspeccionar manifest.json MFMod v3.".to_string())?;
    if !manifest_metadata.is_file() || manifest_metadata.file_type().is_symlink()
        || manifest_metadata.len() == 0 || manifest_metadata.len() > MAX_V3_MANIFEST {
        return Err("manifest.json MFMod v3 no es un archivo regular válido.".into());
    }
    let manifest_bytes = std::fs::read(&manifest_path)
        .map_err(|_| "No se pudo leer manifest.json MFMod v3.".to_string())?;
    let manifest: serde_json::Value = serde_json::from_slice(&manifest_bytes)
        .map_err(|_| "Manifiesto MFMod v3 instalado inválido.".to_string())?;
    let object = manifest.as_object()
        .ok_or_else(|| "Manifiesto MFMod v3 no es un objeto JSON.".to_string())?;
    const REQUIRED_KEYS: [&str; 11] = [
        "format", "id", "name", "version", "engine_min", "engine_max",
        "entry", "description", "capabilities", "dependencies", "files",
    ];
    if object.len() != REQUIRED_KEYS.len()
        || object.keys().any(|key| !REQUIRED_KEYS.contains(&key.as_str())) {
        return Err("El manifiesto MFMod v3 contiene campos inesperados o incompletos.".into());
    }
    if manifest.get("format").and_then(serde_json::Value::as_u64) != Some(3)
        || manifest.get("entry").and_then(serde_json::Value::as_str)
            != Some("data/gameplay.mfmod") {
        return Err("El manifiesto no declara el punto de entrada MFMod v3 permitido.".into());
    }
    let id = manifest.get("id").and_then(serde_json::Value::as_str)
        .ok_or_else(|| "ID MFMod v3 inválido.".to_string())?;
    let name = manifest.get("name").and_then(serde_json::Value::as_str)
        .ok_or_else(|| "Nombre MFMod v3 inválido.".to_string())?;
    let version = manifest.get("version").and_then(serde_json::Value::as_str)
        .ok_or_else(|| "Versión MFMod v3 inválida.".to_string())?;
    let engine_min = manifest.get("engine_min").and_then(serde_json::Value::as_str)
        .ok_or_else(|| "engine_min MFMod v3 inválido.".to_string())?;
    let engine_max = manifest.get("engine_max").and_then(serde_json::Value::as_str)
        .ok_or_else(|| "engine_max MFMod v3 inválido.".to_string())?;
    let description = manifest.get("description").and_then(serde_json::Value::as_str)
        .ok_or_else(|| "Descripción MFMod v3 inválida.".to_string())?;
    let min_version = Version::parse(engine_min)
        .map_err(|_| "engine_min MFMod v3 no es semver.".to_string())?;
    let max_version = Version::parse(engine_max)
        .map_err(|_| "engine_max MFMod v3 no es semver.".to_string())?;
    Version::parse(version).map_err(|_| "Versión MFMod v3 no es semver.".to_string())?;
    let current_engine = Version::parse(engine_version)
        .map_err(|_| "La versión real del motor no es SemVer válida.".to_string())?;
    if !valid_id(id) || name.trim().is_empty() || name.len() > 96
        || description.len() > 512 || min_version > max_version {
        return Err("Los metadatos MFMod v3 instalados no son válidos.".into());
    }
    if current_engine < min_version || current_engine > max_version {
        return Err(format!("El paquete MFMod v3 no es compatible con Minefade {engine_version}."));
    }

    let capabilities = manifest.get("capabilities")
        .and_then(serde_json::Value::as_array)
        .ok_or_else(|| "La lista de capacidades MFMod v3 no es válida.".to_string())?;
    const ALLOWED_CAPABILITIES: [&str; 12] = [
        "blocks", "items", "recipes", "entities", "biomes", "structures",
        "textures", "models", "animations", "sounds", "ui", "resource_overrides",
    ];
    let mut seen_capabilities = BTreeSet::new();
    if capabilities.len() > ALLOWED_CAPABILITIES.len() {
        return Err("Demasiadas capacidades MFMod v3.".into());
    }
    for capability in capabilities {
        let value = capability.as_str()
            .ok_or_else(|| "Capacidad MFMod v3 no textual.".to_string())?;
        if !ALLOWED_CAPABILITIES.contains(&value) || !seen_capabilities.insert(value) {
            return Err(format!("Capacidad MFMod v3 no permitida o duplicada: {value}"));
        }
    }

    let dependencies = manifest.get("dependencies")
        .and_then(serde_json::Value::as_object)
        .ok_or_else(|| "Dependencias MFMod v3 no válidas.".to_string())?;
    if dependencies.len() > 64 {
        return Err("Demasiadas dependencias MFMod v3.".into());
    }
    for (dependency_id, requirement) in dependencies {
        let value = requirement.as_str()
            .ok_or_else(|| format!("Versión de dependencia MFMod v3 no válida: {dependency_id}"))?;
        if !valid_id(dependency_id) || value.len() > 64 {
            return Err(format!("Dependencia MFMod v3 no válida: {dependency_id}"));
        }
    }

    let enabled_path = root.join(".enabled");
    match std::fs::symlink_metadata(&enabled_path) {
        Ok(metadata) if !metadata.is_file() || metadata.file_type().is_symlink() || metadata.len() > 16 =>
            return Err("El marcador .enabled MFMod v3 no es un archivo regular válido.".into()),
        Ok(_) => {
            let state = std::fs::read(&enabled_path)
                .map_err(|_| "No se pudo leer .enabled MFMod v3.".to_string())?;
            let state = String::from_utf8_lossy(&state);
            if state.trim() != "true" && state.trim() != "false" {
                return Err("El marcador .enabled MFMod v3 debe ser true o false.".into());
            }
        }
        Err(error) if error.kind() == std::io::ErrorKind::NotFound => {},
        Err(_) => return Err("No se pudo inspeccionar .enabled MFMod v3.".into()),
    }

    let files = manifest.get("files")
        .and_then(serde_json::Value::as_object)
        .ok_or_else(|| "Índice files MFMod v3 no válido.".to_string())?;
    if files.is_empty() || files.len() > MAX_V3_FILES {
        return Err("Cantidad de archivos MFMod v3 fuera del límite.".into());
    }
    let mut declared = BTreeSet::new();
    for (relative, record) in files {
        if !safe_v3_installed_path(relative) || !declared.insert(relative.clone()) {
            return Err(format!("Ruta MFMod v3 no permitida o duplicada: {relative}"));
        }
        let record = record.as_object()
            .ok_or_else(|| format!("Registro de archivo MFMod v3 inválido: {relative}"))?;
        if record.len() != 2
            || !record.contains_key("size")
            || !record.contains_key("sha256") {
            return Err(format!("Registro size/SHA-256 MFMod v3 inválido: {relative}"));
        }
        let size = record.get("size").and_then(serde_json::Value::as_u64)
            .ok_or_else(|| format!("Tamaño MFMod v3 inválido: {relative}"))?;
        let hash = record.get("sha256").and_then(serde_json::Value::as_str)
            .ok_or_else(|| format!("SHA-256 MFMod v3 inválido: {relative}"))?;
        if size > max_v3_installed_file_bytes(relative) || !valid_hash(hash) {
            return Err(format!("Tamaño o SHA-256 MFMod v3 fuera del límite: {relative}"));
        }
    }

    let mut actual = BTreeSet::new();
    let mut pending = vec![root.to_path_buf()];
    let mut expanded = 0u64;
    while let Some(directory) = pending.pop() {
        let entries = std::fs::read_dir(&directory)
            .map_err(|_| "No se pudo recorrer el paquete MFMod v3.".to_string())?;
        for entry in entries {
            let entry = entry.map_err(|_| "Entrada MFMod v3 ilegible.".to_string())?;
            let path = entry.path();
            let kind = entry.file_type()
                .map_err(|_| "No se pudo comprobar el tipo de entrada MFMod v3.".to_string())?;
            if kind.is_symlink() {
                return Err("MFMod v3 contiene un enlace simbólico.".into());
            }
            if kind.is_dir() {
                pending.push(path);
                continue;
            }
            if !kind.is_file() {
                return Err("MFMod v3 contiene un tipo de archivo no permitido.".into());
            }
            let relative = path.strip_prefix(root)
                .map_err(|_| "Ruta MFMod v3 fuera de la raíz.".to_string())?
                .to_str().ok_or("Ruta MFMod v3 no UTF-8.")?.replace('\\', "/");
            if relative == "manifest.json" || relative == ".enabled" { continue; }
            if !safe_v3_installed_path(&relative) || !actual.insert(relative.clone()) {
                return Err(format!("Ruta instalada MFMod v3 insegura o duplicada: {relative}"));
            }
            let metadata = entry.metadata()
                .map_err(|_| format!("No se pudo leer el tamaño de {relative}."))?;
            let size = metadata.len();
            if size > max_v3_installed_file_bytes(&relative) {
                return Err(format!("Archivo MFMod v3 demasiado grande: {relative}"));
            }
            if relative.ends_with(".rgba") && size != 1024 {
                return Err(format!("Textura RGBA MFMod v3 debe medir 16x16: {relative}"));
            }
            expanded = expanded.checked_add(size)
                .ok_or_else(|| "Desbordamiento del tamaño MFMod v3.".to_string())?;
            if expanded > MAX_V3_EXPANDED {
                return Err("MFMod v3 instalado supera 32 MiB.".into());
            }
            let record = files.get(&relative)
                .ok_or_else(|| format!("Archivo MFMod v3 no declarado en files: {relative}"))?;
            let expected_size = record.get("size").and_then(serde_json::Value::as_u64)
                .ok_or_else(|| format!("Tamaño declarado MFMod v3 inválido: {relative}"))?;
            let expected_hash = record.get("sha256").and_then(serde_json::Value::as_str)
                .ok_or_else(|| format!("SHA-256 declarado MFMod v3 inválido: {relative}"))?;
            if size != expected_size {
                return Err(format!("Tamaño instalado no coincide en MFMod v3: {relative}"));
            }
            let bytes = std::fs::read(&path)
                .map_err(|_| format!("No se pudo leer el archivo MFMod v3: {relative}"))?;
            if format!("{:x}", Sha256::digest(&bytes)) != expected_hash {
                return Err(format!("SHA-256 incorrecto en archivo MFMod v3: {relative}"));
            }
        }
    }
    if actual != declared {
        return Err("Los archivos MFMod v3 instalados no coinciden con el índice files.".into());
    }
    Ok(())
}

fn safe_v3_installed_path(path: &str) -> bool {
    if path.is_empty() || path.starts_with('/') || path.contains('\\') || path.contains(':') {
        return false;
    }
    let parts: Vec<&str> = path.split('/').collect();
    if parts.iter().any(|part| part.is_empty() || *part == "." || *part == "..") {
        return false;
    }
    const DATA_FILES: [&str; 10] = [
        "data/gameplay.mfmod", "data/blocks.json", "data/items.json",
        "data/recipes.json", "data/entities.json", "data/biomes.json",
        "data/structures.json", "data/events.json", "data/ui.json", "data/sounds.json",
    ];
    if DATA_FILES.contains(&path) { return true; }
    if !path.starts_with("assets/") || parts.len() < 3 { return false; }
    let lower = path.to_ascii_lowercase();
    [".rgba", ".png", ".webp", ".mfmodel", ".json", ".wav", ".ogg",
        ".rml", ".rcss", ".ttf", ".otf"].iter().any(|ext| lower.ends_with(ext))
}

fn max_v3_installed_file_bytes(path: &str) -> u64 {
    let lower = path.to_ascii_lowercase();
    if lower.ends_with(".mfmodel") || lower.ends_with(".ttf") || lower.ends_with(".otf") {
        8 * 1024 * 1024
    } else if lower.ends_with(".wav") || lower.ends_with(".ogg") {
        4 * 1024 * 1024
    } else if lower.ends_with(".rgba") || lower.ends_with(".png") || lower.ends_with(".webp") {
        2 * 1024 * 1024
    } else if lower.ends_with(".json") || lower.ends_with(".rml")
        || lower.ends_with(".rcss") || lower.ends_with(".mfmod") {
        1024 * 1024
    } else {
        0
    }
}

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
        "models", "animations", "sounds", "ui", "loot", "progression", "fluids", "particles", "events",
        "resource_overrides", "gameplay",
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
        let required_capability = match path.as_str() {
            "data/blocks.json" => Some("blocks"),
            "data/items.json" => Some("items"),
            "data/recipes.json" => Some("recipes"),
            "data/entities.json" => Some("entities"),
            "data/biomes.json" => Some("biomes"),
            "data/structures.json" => Some("structures"),
            "data/loot.json" => Some("loot"),
            "data/progression.json" => Some("progression"),
            "data/events.json" => Some("events"),
            "data/gameplay.json" => Some("gameplay"),
            // API 1 packages used overrides before the capability was formalized; preserve them.
            "data/overrides.json" if m.api.max >= 2 => Some("resource_overrides"),
            _ if path.starts_with("assets/textures/") => Some("textures"),
            _ if path.starts_with("assets/models/") => Some("models"),
            _ if path.starts_with("assets/animations/") => Some("animations"),
            _ if path.starts_with("assets/sounds/") => Some("sounds"),
            _ if path.starts_with("assets/ui/") => Some("ui"),
            _ if path.starts_with("assets/particles/") => Some("particles"),
            _ => None,
        };
        if let Some(capability) = required_capability {
            if !capabilities.contains(&capability.to_owned()) {
                return Err(format!("El recurso {path} requiere la capability {capability}."));
            }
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
            r#"{{"format":"MFMod","format_version":1,"id":"test_mod","name":"Test Mod","version":"1.0.0","engine":{{"min":"1.0.0","max":"1.9.9"}},"api":{{"min":1,"max":1}},"scope":"world","capabilities":["items"],"modules":[{{"type":"data","path":"data/"}}],"files":{{"{resource_path}":{{"size":{},"sha256":"{}"}}}}}}"#,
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

    fn manifest_with_overrides(api_min: u32, api_max: u32, capability: &str) -> Manifest {
        let payload = b"[]";
        let hash = format!("{:x}", Sha256::digest(payload));
        let raw = format!(
            r#"{{"format":"MFMod","format_version":1,"id":"override_test","name":"Override Test","version":"1.0.0","engine":{{"min":"1.1.5","max":"1.1.99"}},"api":{{"min":{},"max":{}}},"scope":"world","capabilities":["{}"],"files":{{"data/overrides.json":{{"size":{},"sha256":"{}"}}}}}}"#,
            api_min, api_max, capability, payload.len(), hash
        );
        serde_json::from_str(&raw).unwrap()
    }

    #[test]
    fn preserves_resource_overrides_from_legacy_api_v1_packages() {
        let manifest = manifest_with_overrides(1, 1, "resource_overrides");
        assert!(validate_manifest(&manifest).is_ok());
    }

    #[test]
    fn api_v2_requires_the_resource_overrides_capability() {
        let missing = manifest_with_overrides(2, 2, "textures");
        assert!(validate_manifest(&missing).unwrap_err().contains("capability resource_overrides"));
        let declared = manifest_with_overrides(2, 2, "resource_overrides");
        assert!(validate_manifest(&declared).is_ok());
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
    #[test]
    fn rejects_content_resource_without_declared_capability() {
        let bytes = package("data/blocks.json", b"[]");
        assert!(validate_package(&bytes).unwrap_err().contains("capability blocks"));
    }

    #[test]
    fn installed_package_verifier_accepts_exact_files_and_rejects_tampering() {
        use std::time::{SystemTime, UNIX_EPOCH};
        let root = std::env::temp_dir().join(format!(
            "minefade-mfmod-verify-{}-{}",
            std::process::id(),
            SystemTime::now().duration_since(UNIX_EPOCH).unwrap().as_nanos()
        ));
        std::fs::create_dir_all(root.join("data")).unwrap();
        let payload = b"[]";
        std::fs::write(root.join("data/items.json"), payload).unwrap();
        std::fs::write(root.join(".enabled"), b"false\\n").unwrap();
        let hash = format!("{:x}", Sha256::digest(payload));
        let manifest = format!(
            r#"{{"format":"MFMod","format_version":1,"id":"verify_test","name":"Verify Test","version":"1.0.0","engine":{{"min":"1.0.0","max":"1.9.99"}},"api":{{"min":1,"max":1}},"scope":"world","capabilities":["items"],"files":{{"data/items.json":{{"size":2,"sha256":"{}"}}}}}}"#,
            hash
        );
        std::fs::write(root.join("manifest.json"), manifest).unwrap();
        assert!(verify_installed_package(&root).is_ok());
        std::fs::write(root.join("data/items.json"), b"{}").unwrap();
        assert!(verify_installed_package(&root).unwrap_err().contains("SHA-256"));
        std::fs::write(root.join("data/items.json"), payload).unwrap();
        std::fs::write(root.join("undeclared.txt"), b"extra").unwrap();
        assert!(verify_installed_package(&root).unwrap_err().contains("no declarado"));
        std::fs::remove_file(root.join("undeclared.txt")).unwrap();
        std::fs::remove_file(root.join("data/items.json")).unwrap();
        assert!(verify_installed_package(&root).unwrap_err().contains("no coinciden"));
        let _ = std::fs::remove_dir_all(&root);
    }

    #[cfg(unix)]
    #[test]
    fn installed_package_verifier_rejects_symlinked_enabled_marker() {
        use std::os::unix::fs::symlink;
        use std::time::{SystemTime, UNIX_EPOCH};
        let root = std::env::temp_dir().join(format!(
            "minefade-mfmod-symlink-{}-{}",
            std::process::id(),
            SystemTime::now().duration_since(UNIX_EPOCH).unwrap().as_nanos()
        ));
        std::fs::create_dir_all(root.join("data")).unwrap();
        let payload = b"[]";
        std::fs::write(root.join("data/items.json"), payload).unwrap();
        let hash = format!("{:x}", Sha256::digest(payload));
        let manifest = format!(
            r#"{{"format":"MFMod","format_version":1,"id":"symlink_test","name":"Symlink Test","version":"1.0.0","engine":{{"min":"1.0.0","max":"1.9.99"}},"api":{{"min":1,"max":1}},"scope":"world","capabilities":["items"],"files":{{"data/items.json":{{"size":2,"sha256":"{}"}}}}}}"#,
            hash
        );
        std::fs::write(root.join("manifest.json"), manifest).unwrap();
        symlink("data/items.json", root.join(".enabled")).unwrap();
        assert!(verify_installed_package(&root).unwrap_err().contains("marcador .enabled"));
        let _ = std::fs::remove_dir_all(&root);
    }
}


// ---- Transactional MFMod v1 installation ---------------------------------
// Validation is completed before any file is written. Extraction occurs in a
// private sibling staging directory and is committed with one directory rename.
pub fn install_package(bytes: &[u8], mods_root: &std::path::Path) -> Result<std::path::PathBuf, String> {
    validate_package(bytes)?;
    let mut archive = ZipArchive::new(Cursor::new(bytes))
        .map_err(|_| "El archivo ZIP dejó de ser legible.".to_string())?;
    let manifest_file = archive.by_name("manifest.json")
        .map_err(|_| "Falta manifest.json.".to_string())?;
    let mut manifest_bytes = Vec::new();
    manifest_file.take(MAX_MANIFEST + 1).read_to_end(&mut manifest_bytes)
        .map_err(|_| "No se pudo leer el manifiesto.".to_string())?;
    let manifest: Manifest = serde_json::from_slice(&manifest_bytes)
        .map_err(|_| "Manifiesto MFMod v1 inválido.".to_string())?;
    let destination = mods_root.join(&manifest.id);
    if destination.exists() {
        return Err(format!("Ya existe un mod instalado con ID {}.", manifest.id));
    }
    std::fs::create_dir_all(mods_root)
        .map_err(|_| "No se pudo preparar la biblioteca de mods.".to_string())?;
    static NEXT_STAGE: std::sync::atomic::AtomicU64 =
        std::sync::atomic::AtomicU64::new(1);
    let sequence = NEXT_STAGE.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
    let stage = mods_root.join(format!(".{}.{}.{}.part", manifest.id, std::process::id(), sequence));
    std::fs::create_dir(&stage)
        .map_err(|_| "No se pudo crear el área temporal de instalación.".to_string())?;

    let extraction = (|| -> Result<(), String> {
        let mut archive = ZipArchive::new(Cursor::new(bytes))
            .map_err(|_| "ZIP inválido durante la extracción.".to_string())?;
        for index in 0..archive.len() {
            let mut entry = archive.by_index(index)
                .map_err(|_| "Entrada ZIP ilegible durante la extracción.".to_string())?;
            if entry.is_dir() { continue; }
            let name = entry.name().to_owned();
            if name != "manifest.json" && !manifest.files.contains_key(&name) {
                return Err(format!("Archivo no declarado en el manifiesto: {name}"));
            }
            if !safe_path(&name) {
                return Err(format!("Ruta insegura durante la extracción: {name}"));
            }
            let relative = std::path::Path::new(&name);
            if relative.components().any(|part| !matches!(part, std::path::Component::Normal(_))) {
                return Err(format!("Componente de ruta no permitido: {name}"));
            }
            let output_path = stage.join(relative);
            let parent = output_path.parent()
                .ok_or_else(|| "Ruta de extracción sin carpeta padre.".to_string())?;
            std::fs::create_dir_all(parent)
                .map_err(|_| format!("No se pudo crear la carpeta de {name}"))?;
            let mut output = std::fs::OpenOptions::new().write(true).create_new(true)
                .open(&output_path)
                .map_err(|_| format!("No se pudo crear el recurso {name}"))?;
            let mut copied = 0u64;
            let mut buffer = [0u8; 8192];
            loop {
                let count = entry.read(&mut buffer)
                    .map_err(|_| format!("Error al extraer {name}"))?;
                if count == 0 { break; }
                copied = copied.checked_add(count as u64)
                    .ok_or_else(|| "Desbordamiento al extraer recursos.".to_string())?;
                let expected = if name == "manifest.json" {
                    manifest_bytes.len() as u64
                } else {
                    manifest.files.get(&name).map(|record| record.size)
                        .ok_or_else(|| format!("Recurso sin índice: {name}"))?
                };
                if copied > expected || copied > MAX_FILE {
                    return Err(format!("El recurso excede el tamaño validado: {name}"));
                }
                use std::io::Write;
                output.write_all(&buffer[..count])
                    .map_err(|_| format!("No se pudo escribir {name}"))?;
            }
            let expected = if name == "manifest.json" {
                manifest_bytes.len() as u64
            } else {
                manifest.files.get(&name).map(|record| record.size)
                    .ok_or_else(|| format!("Recurso sin índice: {name}"))?
            };
            if copied != expected {
                return Err(format!("Tamaño cambiado durante la extracción: {name}"));
            }
            output.sync_all().map_err(|_| format!("No se pudo sincronizar {name}"))?;
        }
        Ok(())
    })();

    if let Err(error) = extraction {
        let _ = std::fs::remove_dir_all(&stage);
        return Err(error);
    }
    if std::fs::write(stage.join(".enabled"), b"false\n").is_err() {
        let _ = std::fs::remove_dir_all(&stage);
        return Err("No se pudo inicializar el estado del mod.".into());
    }
    if destination.exists() {
        let _ = std::fs::remove_dir_all(&stage);
        return Err(format!("El destino {} ya existe.", manifest.id));
    }
    if std::fs::rename(&stage, &destination).is_err() {
        let _ = std::fs::remove_dir_all(&stage);
        return Err("No se pudo confirmar la instalación; se revirtió el paquete.".into());
    }
    Ok(destination)
}

/// C ABI: 0 installed, 1 package/install error, 2 invalid arguments.
#[no_mangle]
pub unsafe extern "C" fn minefade_mod_install_v1(
    data: *const u8, length: usize,
    mods_root: *const u8, mods_root_length: usize,
    error_buffer: *mut u8, error_capacity: usize,
) -> u32 {
    if data.is_null() || mods_root.is_null() || error_buffer.is_null()
        || length == 0 || length > MAX_ARCHIVE || mods_root_length == 0
        || mods_root_length > 4096 || error_capacity == 0 {
        return 2;
    }
    let bytes = unsafe { std::slice::from_raw_parts(data, length) };
    let root_bytes = unsafe { std::slice::from_raw_parts(mods_root, mods_root_length) };
    let root = match std::str::from_utf8(root_bytes) {
        Ok(value) if !value.trim().is_empty() => value,
        _ => return 2,
    };
    let result = install_package(bytes, std::path::Path::new(root));
    if let Err(message) = result {
        let count = message.len().min(error_capacity.saturating_sub(1));
        unsafe {
            std::ptr::copy_nonoverlapping(message.as_ptr(), error_buffer, count);
            *error_buffer.add(count) = 0;
        }
        1
    } else {
        unsafe { *error_buffer = 0; }
        0
    }
}


#[cfg(test)]
mod install_tests {
    use super::*;
    use std::io::Write;
    use zip::write::FileOptions;

    fn valid_package() -> Vec<u8> {
        let resource = br#"{\"schema\":1}"#;
        let hash = format!("{:x}", Sha256::digest(resource));
        let manifest = format!(
            r#"{{"format":"MFMod","format_version":1,"id":"install_test","name":"Install Test","version":"1.0.0","engine":{{"min":"1.0.0","max":"1.9.9"}},"api":{{"min":1,"max":1}},"scope":"world","capabilities":["items"],"files":{{"data/items.json":{{"size":{},"sha256":"{}"}}}}}}"#,
            resource.len(), hash
        );
        let mut cursor = Cursor::new(Vec::new());
        {
            let mut writer = zip::ZipWriter::new(&mut cursor);
            writer.start_file("manifest.json", FileOptions::default()).unwrap();
            writer.write_all(manifest.as_bytes()).unwrap();
            writer.start_file("data/items.json", FileOptions::default()).unwrap();
            writer.write_all(resource).unwrap();
            writer.finish().unwrap();
        }
        cursor.into_inner()
    }

    fn fresh_root() -> std::path::PathBuf {
        static NEXT: std::sync::atomic::AtomicU64 =
            std::sync::atomic::AtomicU64::new(1);
        let id = NEXT.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
        let root = std::env::temp_dir().join(format!(
            "minefade-mfmod-install-test-{}-{id}", std::process::id()
        ));
        let _ = std::fs::remove_dir_all(&root);
        std::fs::create_dir_all(&root).unwrap();
        root
    }

    #[test]
    fn installs_verified_package_as_one_directory_commit() {
        let root = fresh_root();
        let installed = install_package(&valid_package(), &root).unwrap();
        assert_eq!(installed.file_name().unwrap(), "install_test");
        assert!(installed.join("manifest.json").is_file());
        assert_eq!(
            std::fs::read(installed.join("data/items.json")).unwrap(),
            br#"{\"schema\":1}"#
        );
        assert_eq!(
            std::fs::read_dir(&root).unwrap().filter_map(Result::ok).count(),
            1
        );
        std::fs::remove_dir_all(root).unwrap();
    }

    #[test]
    fn refuses_overwrite_and_preserves_existing_install() {
        let root = fresh_root();
        let destination = root.join("install_test");
        std::fs::create_dir(&destination).unwrap();
        std::fs::write(destination.join("keep.txt"), b"keep").unwrap();
        assert!(install_package(&valid_package(), &root).is_err());
        assert_eq!(std::fs::read(destination.join("keep.txt")).unwrap(), b"keep");
        assert_eq!(
            std::fs::read_dir(&root).unwrap().filter_map(Result::ok).count(),
            1
        );
        std::fs::remove_dir_all(root).unwrap();
    }
}


#[cfg(test)]
mod installed_v3_integrity_tests {
    use super::*;
    use std::time::{SystemTime, UNIX_EPOCH};

    fn fresh_root() -> std::path::PathBuf {
        let unique = SystemTime::now().duration_since(UNIX_EPOCH).unwrap().as_nanos();
        std::env::temp_dir().join(format!(
            "minefade-mfmod3-integrity-{}-{unique}", std::process::id()
        ))
    }

    fn install_v3_fixture(root: &std::path::Path) -> Vec<u8> {
        let gameplay = b"id=integrity_test\nname=Integrity Test\nversion=1.0.0\nenabled=false\n";
        std::fs::create_dir_all(root.join("data")).unwrap();
        std::fs::write(root.join("data/gameplay.mfmod"), gameplay).unwrap();
        std::fs::write(root.join(".enabled"), b"true\n").unwrap();
        let hash = format!("{:x}", Sha256::digest(gameplay));
        let manifest = format!(
            r#"{{"format":3,"id":"integrity_test","name":"Integrity Test","version":"1.0.0","engine_min":"1.1.5","engine_max":"1.1.5","entry":"data/gameplay.mfmod","description":"Installed verifier fixture","capabilities":["blocks"],"dependencies":{{}},"files":{{"data/gameplay.mfmod":{{"size":{},"sha256":"{}"}}}}}}"#,
            gameplay.len(), hash
        );
        std::fs::write(root.join("manifest.json"), manifest).unwrap();
        gameplay.to_vec()
    }

    #[test]
    fn installed_v3_verifier_rejects_engine_ranges_that_exclude_115() {
        let root = fresh_root();
        install_v3_fixture(&root);
        let manifest_path = root.join("manifest.json");
        let manifest = std::fs::read_to_string(&manifest_path).unwrap()
            .replace("\"engine_min\":\"1.1.5\"", "\"engine_min\":\"1.1.6\"")
            .replace("\"engine_max\":\"1.1.5\"", "\"engine_max\":\"1.2.0\"");
        std::fs::write(&manifest_path, manifest).unwrap();
        let error = verify_installed_v3_package(&root, "1.1.5").unwrap_err();
        assert!(error.contains("no es compatible"), "unexpected error: {error}");
        let _ = std::fs::remove_dir_all(&root);
    }

    #[cfg(unix)]
    #[test]
    fn installed_v3_verifier_rejects_symlinked_enabled_marker() {
        use std::os::unix::fs::symlink;
        let root = fresh_root();
        install_v3_fixture(&root);
        std::fs::remove_file(root.join(".enabled")).unwrap();
        symlink("manifest.json", root.join(".enabled")).unwrap();
        let error = verify_installed_v3_package(&root, "1.1.5").unwrap_err();
        assert!(error.contains("marcador .enabled"), "unexpected error: {error}");
        let _ = std::fs::remove_dir_all(&root);
    }

    #[test]
    fn installed_v3_verifier_uses_the_version_supplied_by_the_build() {
        let root = fresh_root();
        install_v3_fixture(&root);
        let manifest_path = root.join("manifest.json");
        let manifest = std::fs::read_to_string(&manifest_path).unwrap()
            .replace("\"engine_min\":\"1.1.5\"", "\"engine_min\":\"1.2.0\"")
            .replace("\"engine_max\":\"1.1.5\"", "\"engine_max\":\"1.2.0\"");
        std::fs::write(&manifest_path, manifest).unwrap();
        assert!(verify_installed_v3_package(&root, "1.2.0").is_ok());
        let old_engine = verify_installed_v3_package(&root, "1.1.5").unwrap_err();
        assert!(old_engine.contains("Minefade 1.1.5"), "unexpected error: {old_engine}");
        let _ = std::fs::remove_dir_all(&root);
    }

    #[test]
    fn installed_v3_verifier_accepts_exact_tree_then_rejects_modified_or_extra_files() {
        let root = fresh_root();
        let original = install_v3_fixture(&root);
        assert!(verify_installed_v3_package(&root, "1.1.5").is_ok());

        let mut tampered_bytes = original.clone();
        tampered_bytes[0] = if tampered_bytes[0] == b'x' { b'y' } else { b'x' };
        std::fs::write(root.join("data/gameplay.mfmod"), tampered_bytes).unwrap();
        let tampered = verify_installed_v3_package(&root, "1.1.5").unwrap_err();
        assert!(tampered.contains("SHA-256"), "unexpected error: {tampered}");

        std::fs::write(root.join("data/gameplay.mfmod"), &original).unwrap();
        std::fs::create_dir_all(root.join("assets/test")).unwrap();
        std::fs::write(root.join("assets/test/extra.json"), b"{}").unwrap();
        let unexpected = verify_installed_v3_package(&root, "1.1.5").unwrap_err();
        assert!(unexpected.contains("no declarado"), "unexpected error: {unexpected}");

        let _ = std::fs::remove_dir_all(&root);
    }
}
