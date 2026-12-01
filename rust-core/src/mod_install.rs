//! Secure, bounded installation of data-only MFMod v2/v3 ZIP packages.
use serde_json::Value;
use sha2::{Digest, Sha256};
use std::collections::{BTreeMap, HashSet};
use std::fs::{self, File, OpenOptions};
use std::io::{Cursor, Read, Write};
use std::path::{Component, Path};
use std::time::{SystemTime, UNIX_EPOCH};
use zip::ZipArchive;

const MAX_ARCHIVE_BYTES: usize = 20 * 1024 * 1024;
const MAX_EXPANDED_BYTES: usize = 32 * 1024 * 1024;
const MAX_ENTRIES: usize = 257;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum InstallError {
    InvalidArchive,
    TooLarge,
    InvalidManifest,
    IncompatibleEngine,
    InvalidPayload,
    UnsafePath,
    AlreadyInstalled,
    Io,
}

fn id_valid(value: &str) -> bool {
    let b = value.as_bytes();
    (2..=64).contains(&b.len()) && b[0].is_ascii_lowercase()
        && b.iter().all(|c| c.is_ascii_lowercase() || c.is_ascii_digit() || matches!(*c, b'_' | b'.' | b'-'))
}

fn semantic_version(value: &str) -> bool {
    let p: Vec<_> = value.split('.').collect();
    p.len() == 3 && p.iter().all(|part| !part.is_empty() && part.len() <= 3
        && part.bytes().all(|b| b.is_ascii_digit()))
}

fn safe_relative(name: &str) -> bool {
    if name.is_empty() || name.starts_with('/') || name.contains('\\') || name.contains(':') {
        return false;
    }
    let path = Path::new(name);
    if path.is_absolute() { return false; }
    path.components().all(|component| matches!(component, Component::Normal(_)))
        && !name.split('/').any(|part| part.is_empty() || part == "." || part == "..")
}

fn safe_v3_entry(name: &str) -> bool {
    if !safe_relative(name) { return false; }
    let data = matches!(name,
        "data/gameplay.mfmod" | "data/blocks.json" | "data/items.json" |
        "data/recipes.json" | "data/entities.json" | "data/biomes.json" |
        "data/structures.json" | "data/ui.json" | "data/sounds.json");
    if data { return true; }
    if !name.starts_with("assets/") || name.split('/').count() < 3 { return false; }
    let lower = name.to_ascii_lowercase();
    [".rgba", ".png", ".webp", ".mfmodel", ".json", ".wav", ".ogg",
     ".rml", ".rcss", ".ttf", ".otf"].iter().any(|suffix| lower.ends_with(suffix))
}

fn max_entry_bytes(name: &str, format: u64) -> usize {
    if name == "manifest.json" { return if format == 2 { 8192 } else { 65536 }; }
    if format == 2 {
        return if name == "data/gameplay.mfmod" { 32768 } else { 0 };
    }
    let lower = name.to_ascii_lowercase();
    if lower.ends_with(".mfmodel") || lower.ends_with(".ttf") || lower.ends_with(".otf") {
        8 * 1024 * 1024
    } else if lower.ends_with(".wav") || lower.ends_with(".ogg") {
        4 * 1024 * 1024
    } else if lower.ends_with(".rgba") || lower.ends_with(".png") || lower.ends_with(".webp") {
        2 * 1024 * 1024
    } else if lower.ends_with(".json") || lower.ends_with(".rml") || lower.ends_with(".rcss")
        || lower.ends_with(".mfmod") {
        1024 * 1024
    } else { 0 }
}

fn sha256_hex(bytes: &[u8]) -> String {
    let digest = Sha256::digest(bytes);
    let mut output = String::with_capacity(64);
    for byte in digest { use std::fmt::Write as _; let _ = write!(output, "{byte:02x}"); }
    output
}

fn json_string<'a>(value: &'a Value, key: &str) -> Result<&'a str, InstallError> {
    value.get(key).and_then(Value::as_str).ok_or(InstallError::InvalidManifest)
}

fn gameplay_identity(bytes: &[u8]) -> Result<(String, String), InstallError> {
    if !crate::mods::validate_mod_data(bytes) { return Err(InstallError::InvalidPayload); }
    let text = std::str::from_utf8(bytes).map_err(|_| InstallError::InvalidPayload)?;
    let mut id = None;
    let mut name = None;
    for line in text.lines() {
        let line = line.trim();
        if let Some((key, value)) = line.split_once('=') {
            match key.trim() {
                "id" => id = Some(value.trim().to_owned()),
                "name" => name = Some(value.trim().to_owned()),
                _ => {}
            }
        }
    }
    let id = id.ok_or(InstallError::InvalidPayload)?;
    let name = name.ok_or(InstallError::InvalidPayload)?;
    if !id_valid(&id) || name.trim().is_empty() { return Err(InstallError::InvalidPayload); }
    Ok((id, name))
}

fn validate_manifest(manifest_bytes: &[u8], entries: &BTreeMap<String, Vec<u8>>,
                     engine_version: &str) -> Result<(String, u64), InstallError> {
    if manifest_bytes.is_empty() || manifest_bytes.len() > 65536 || !semantic_version(engine_version) {
        return Err(InstallError::InvalidManifest);
    }
    let manifest: Value = serde_json::from_slice(manifest_bytes).map_err(|_| InstallError::InvalidManifest)?;
    let format = manifest.get("format").and_then(Value::as_u64).ok_or(InstallError::InvalidManifest)?;
    let (allowed, required_count) : (HashSet<&str>, usize) = if format == 2 {
        (["format","id","name","version","engine_min","engine_max","entry","sha256"].into_iter().collect(), 8)
    } else if format == 3 {
        (["format","id","name","version","engine_min","engine_max","entry","description",
          "capabilities","dependencies","files","conflicts"].into_iter().collect(), 11)
    } else { return Err(InstallError::InvalidManifest); };
    let object = manifest.as_object().ok_or(InstallError::InvalidManifest)?;
    if object.len() < required_count || object.len() > allowed.len()
        || object.keys().any(|key| !allowed.contains(key.as_str())) {
        return Err(InstallError::InvalidManifest);
    }
    let id = json_string(&manifest, "id")?;
    let name = json_string(&manifest, "name")?;
    let version = json_string(&manifest, "version")?;
    let minimum = json_string(&manifest, "engine_min")?;
    let maximum = json_string(&manifest, "engine_max")?;
    if !id_valid(id) || name.trim().is_empty() || name.encode_utf16().count() > 96
        || !semantic_version(version) || !semantic_version(minimum) || !semantic_version(maximum)
        || crate::mods::compare_versions(minimum, maximum).unwrap_or(1) > 0
        || crate::mods::compare_versions(minimum, engine_version).unwrap_or(1) > 0
        || crate::mods::compare_versions(engine_version, maximum).unwrap_or(1) > 0
        || json_string(&manifest, "entry")? != "data/gameplay.mfmod" {
        return Err(InstallError::IncompatibleEngine);
    }
    let gameplay = entries.get("data/gameplay.mfmod").ok_or(InstallError::InvalidPayload)?;
    let (payload_id, payload_name) = gameplay_identity(gameplay)?;
    if payload_id != id || payload_name != name { return Err(InstallError::InvalidPayload); }

    if format == 2 {
        if manifest_bytes.len() > 8192 || object.len() != 8 || entries.len() != 1 { return Err(InstallError::InvalidManifest); }
        let expected = json_string(&manifest, "sha256")?;
        if expected.len() != 64 || expected != sha256_hex(gameplay) {
            return Err(InstallError::InvalidPayload);
        }
    } else {
        if object.len() != 11 && object.len() != 12 || json_string(&manifest, "description")?.encode_utf16().count() > 512 { return Err(InstallError::InvalidManifest); }
        let files = manifest.get("files").and_then(Value::as_object).ok_or(InstallError::InvalidManifest)?;
        if files.is_empty() || files.len() > 256 || files.len() != entries.len() {
            return Err(InstallError::InvalidManifest);
        }
        for (path, record) in files {
            if !safe_v3_entry(path) { return Err(InstallError::UnsafePath); }
            let bytes = entries.get(path).ok_or(InstallError::InvalidPayload)?;
            let size = record.get("size").and_then(Value::as_u64).ok_or(InstallError::InvalidManifest)?;
            let hash = record.get("sha256").and_then(Value::as_str).ok_or(InstallError::InvalidManifest)?;
            if size != bytes.len() as u64 || hash != sha256_hex(bytes) {
                return Err(InstallError::InvalidPayload);
            }
        }
        let capabilities = manifest.get("capabilities").and_then(Value::as_array).ok_or(InstallError::InvalidManifest)?;
        let allowed_caps: HashSet<&str> = ["blocks","items","recipes","entities","biomes","structures",
            "textures","models","animations","sounds","ui"].into_iter().collect();
        let mut seen_caps = HashSet::new();
        for cap in capabilities {
            let cap = cap.as_str().ok_or(InstallError::InvalidManifest)?;
            if !allowed_caps.contains(cap) || !seen_caps.insert(cap) { return Err(InstallError::InvalidManifest); }
        }
        let dependencies = manifest.get("dependencies").and_then(Value::as_object).ok_or(InstallError::InvalidManifest)?;
        if dependencies.len() > 64 { return Err(InstallError::InvalidManifest); }
        for (dep, minimum) in dependencies {
            if !id_valid(dep) || !minimum.as_str().map(semantic_version).unwrap_or(false) {
                return Err(InstallError::InvalidManifest);
            }
        }
        if let Some(conflicts) = manifest.get("conflicts") {
            let conflicts = conflicts.as_array().ok_or(InstallError::InvalidManifest)?;
            if conflicts.len() > 64 { return Err(InstallError::InvalidManifest); }
            let mut seen = HashSet::new();
            for conflict in conflicts {
                let conflict = conflict.as_str().ok_or(InstallError::InvalidManifest)?;
                if !id_valid(conflict) || conflict == id || !seen.insert(conflict) {
                    return Err(InstallError::InvalidManifest);
                }
            }
        }
    }
    Ok((id.to_owned(), format))
}

fn write_entry(root: &Path, name: &str, bytes: &[u8]) -> Result<(), InstallError> {
    if !safe_relative(name) { return Err(InstallError::UnsafePath); }
    let target = root.join(name);
    let parent = target.parent().ok_or(InstallError::UnsafePath)?;
    fs::create_dir_all(parent).map_err(|_| InstallError::Io)?;
    let mut file = OpenOptions::new().write(true).create_new(true).open(&target)
        .map_err(|_| InstallError::Io)?;
    file.write_all(bytes).map_err(|_| InstallError::Io)?;
    file.sync_all().map_err(|_| InstallError::Io)?;
    Ok(())
}

pub fn install_archive(archive_bytes: &[u8], destination_root: &Path,
                       engine_version: &str) -> Result<(String, bool), InstallError> {
    if archive_bytes.is_empty() { return Err(InstallError::InvalidArchive); }
    if archive_bytes.len() > MAX_ARCHIVE_BYTES { return Err(InstallError::TooLarge); }
    let mut archive = ZipArchive::new(Cursor::new(archive_bytes)).map_err(|_| InstallError::InvalidArchive)?;
    if archive.len() == 0 || archive.len() > MAX_ENTRIES { return Err(InstallError::TooLarge); }

    let mut entries = BTreeMap::<String, Vec<u8>>::new();
    let mut seen = HashSet::<String>::new();
    let mut expanded_total = 0usize;
    let mut manifest_bytes = None;
    let mut format_hint = 0u64;
    for index in 0..archive.len() {
        let mut file = archive.by_index(index).map_err(|_| InstallError::InvalidArchive)?;
        let name = file.name().to_owned();
        if file.is_dir() {
            if name == "data/" { continue; }
            return Err(InstallError::UnsafePath);
        }
        if !safe_relative(&name) || !seen.insert(name.clone()) { return Err(InstallError::UnsafePath); }
        if file.unix_mode().map(|mode| mode & 0o170000 == 0o120000).unwrap_or(false) {
            return Err(InstallError::UnsafePath);
        }
        let maximum = if name == "manifest.json" { 65536 } else {
            if format_hint == 2 { max_entry_bytes(&name, 2) }
            else if name == "data/gameplay.mfmod" { 1024 * 1024 }
            else { max_entry_bytes(&name, 3) }
        };
        if maximum == 0 { return Err(InstallError::UnsafePath); }
        let mut bytes = Vec::with_capacity((file.size() as usize).min(maximum));
        let mut limited = (&mut file).take((maximum as u64) + 1);
        limited.read_to_end(&mut bytes).map_err(|_| InstallError::InvalidArchive)?;
        if bytes.len() > maximum { return Err(InstallError::TooLarge); }
        expanded_total = expanded_total.checked_add(bytes.len()).ok_or(InstallError::TooLarge)?;
        if expanded_total > MAX_EXPANDED_BYTES { return Err(InstallError::TooLarge); }
        if name == "manifest.json" {
            if bytes.len() < 2 { return Err(InstallError::InvalidManifest); }
            let manifest: Value = serde_json::from_slice(&bytes).map_err(|_| InstallError::InvalidManifest)?;
            format_hint = manifest.get("format").and_then(Value::as_u64).unwrap_or(0);
            manifest_bytes = Some(bytes);
        } else {
            entries.insert(name, bytes);
        }
    }
    let manifest = manifest_bytes.ok_or(InstallError::InvalidManifest)?;
    let (id, format) = validate_manifest(&manifest, &entries, engine_version)?;
    if format == 2 && (entries.len() != 1 || seen.len() > 3) {
        return Err(InstallError::InvalidManifest);
    }
    if format == 3 && (entries.len() > 256 || !entries.keys().all(|name| safe_v3_entry(name))) {
        return Err(InstallError::InvalidManifest);
    }

    fs::create_dir_all(destination_root).map_err(|_| InstallError::Io)?;
    let destination = destination_root.join(&id);
    if destination.exists() { return Ok((id, true)); }

    let nonce = SystemTime::now().duration_since(UNIX_EPOCH)
        .map_err(|_| InstallError::Io)?.as_nanos();
    let staging = destination_root.join(format!(".{id}-{nonce}.part"));
    fs::create_dir(&staging).map_err(|_| InstallError::Io)?;
    let install_result = (|| {
        write_entry(&staging, "manifest.json", &manifest)?;
        for (name, bytes) in &entries { write_entry(&staging, name, bytes)?; }
        File::open(&staging).and_then(|dir| dir.sync_all()).ok();
        fs::rename(&staging, &destination).map_err(|_| InstallError::Io)?;
        File::open(destination_root).and_then(|dir| dir.sync_all()).ok();
        Ok::<(), InstallError>(())
    })();
    if install_result.is_err() { let _ = fs::remove_dir_all(&staging); }
    install_result?;
    Ok((id, false))
}

/// C ABI return codes: 0 installed, 1 already present, negative means rejected.
pub unsafe fn install_archive_ffi(
    data: *const u8, length: usize, destination_root: *const core::ffi::c_char,
    engine_version: *const core::ffi::c_char, output_id: *mut core::ffi::c_char,
    output_capacity: usize,
) -> i32 {
    if data.is_null() || destination_root.is_null() || engine_version.is_null()
        || output_id.is_null() || length == 0 || output_capacity < 2 { return -1; }
    let bytes = core::slice::from_raw_parts(data, length);
    let root = match std::ffi::CStr::from_ptr(destination_root).to_str() { Ok(v) => v, Err(_) => return -1 };
    let version = match std::ffi::CStr::from_ptr(engine_version).to_str() { Ok(v) => v, Err(_) => return -1 };
    let result = match install_archive(bytes, Path::new(root), version) {
        Ok((id, existed)) => (id, existed),
        Err(InstallError::AlreadyInstalled) => return 1,
        Err(InstallError::TooLarge) => return -2,
        Err(InstallError::IncompatibleEngine) => return -3,
        Err(InstallError::Io) => return -4,
        Err(_) => return -5,
    };
    let (id, existed) = result;
    let id_bytes = id.as_bytes();
    if id_bytes.len() + 1 > output_capacity { return -6; }
    let output = core::slice::from_raw_parts_mut(output_id as *mut u8, output_capacity);
    output[..id_bytes.len()].copy_from_slice(id_bytes);
    output[id_bytes.len()] = 0;
    if existed { 1 } else { 0 }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn rejects_traversal_and_platform_paths() {
        assert!(!safe_relative("../escape"));
        assert!(!safe_relative("assets/../../escape.png"));
        assert!(!safe_relative("/absolute/file"));
        assert!(!safe_relative("C:/escape"));
        assert!(!safe_relative("assets\\escape.png"));
    }

    #[test]
    fn allowlists_v3_resource_paths_and_extensions() {
        assert!(safe_v3_entry("assets/mypack/textures/stone.png"));
        assert!(safe_v3_entry("data/gameplay.mfmod"));
        assert!(!safe_v3_entry("assets/mypack/run.sh"));
        assert!(!safe_v3_entry("native/libminefade.so"));
    }

    #[test]
    fn hashes_are_sha256_hex() {
        assert_eq!(sha256_hex(b"abc"),
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    }
}
