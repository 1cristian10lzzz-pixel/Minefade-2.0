//! Rust-owned validation and version logic for Minefade data-only mods.
use std::collections::HashMap;

const MAX_BYTES: usize = 32 * 1024;
const MAX_LINES: usize = 128;
const MAX_VALUE_BYTES: usize = 512;

fn supported_key(key: &str) -> bool {
    matches!(key,
        "id" | "name" | "version" | "description" | "enabled" |
        "spawn.sheep" | "spawn.cow" | "spawn.bird" | "spawn.pig" |
        "spawn.rabbit" | "spawn.zombie" | "spawn.skeleton" |
        "player.speed" | "player.jump" | "player.crouch_speed" |
        "entity.speed" | "entity.passive_speed" | "entity.hostile_speed" |
        "entity.flee_radius" | "entity.alert_radius" | "entity.spawn_radius" |
        "world.day_speed" | "world.entity_cap" | "world.spawn_interval" |
        "world.spawn_distance" | "world.passive_cap" |
        "drops.pickup_radius" | "drops.lifetime" | "drops.quantity" |
        "mining.speed")
}

fn id_is_valid(value: &str) -> bool {
    let bytes = value.as_bytes();
    if !(2..=64).contains(&bytes.len()) || !bytes[0].is_ascii_lowercase() && !bytes[0].is_ascii_digit() {
        return false;
    }
    bytes.iter().all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || matches!(*b, b'_' | b'.' | b'-'))
}

fn int_range(values: &HashMap<String, String>, key: &str, min: i64, max: i64) -> bool {
    values.get(key).map_or(true, |v| v.parse::<i64>().map_or(false, |n| (min..=max).contains(&n)))
}
fn float_range(values: &HashMap<String, String>, key: &str, min: f32, max: f32) -> bool {
    values.get(key).map_or(true, |v| v.parse::<f32>().map_or(false, |n| n.is_finite() && n >= min && n <= max))
}

pub fn validate_mod_data(bytes: &[u8]) -> bool {
    if bytes.is_empty() || bytes.len() > MAX_BYTES { return false; }
    let Ok(text) = std::str::from_utf8(bytes) else { return false; };
    let mut values = HashMap::<String, String>::new();
    let mut line_count = 0usize;
    for raw in text.lines() {
        line_count += 1;
        if line_count > MAX_LINES { return false; }
        let line = raw.trim();
        if line.is_empty() || line.starts_with('#') { continue; }
        let Some((key, value)) = line.split_once('=') else { return false; };
        let key = key.trim();
        let value = value.trim();
        if key.is_empty() || key.len() > 64 || value.encode_utf16().count() > MAX_VALUE_BYTES
            || !key.bytes().all(|b| b.is_ascii_alphanumeric() || matches!(b, b'_' | b'.' | b'-'))
            || !supported_key(key) || values.contains_key(key) {
            return false;
        }
        values.insert(key.to_owned(), value.to_owned());
    }
    let Some(id) = values.get("id") else { return false; };
    let Some(name) = values.get("name") else { return false; };
    if !id_is_valid(id) || name.trim().is_empty() || name.encode_utf16().count() > 96
        || !matches!(values.get("version").map(String::as_str), Some("1" | "1.0"))
        || !matches!(values.get("enabled").map(String::as_str), Some("true" | "false"))
        || values.get("description").map_or(false, |v| v.encode_utf16().count() > 512) {
        return false;
    }
    for key in ["spawn.sheep", "spawn.cow", "spawn.bird", "spawn.pig", "spawn.rabbit", "spawn.zombie", "spawn.skeleton"] {
        if !int_range(&values, key, 0, 24) { return false; }
    }
    let floats = [
        ("player.speed", 0.5, 2.0), ("player.jump", 0.75, 1.5),
        ("player.crouch_speed", 0.25, 1.0), ("entity.speed", 0.5, 2.0),
        ("entity.passive_speed", 0.5, 2.0), ("entity.hostile_speed", 0.5, 2.0),
        ("entity.flee_radius", 2.0, 16.0), ("entity.alert_radius", 4.0, 32.0),
        ("entity.spawn_radius", 1.0, 8.0), ("world.day_speed", 0.25, 4.0),
        ("drops.pickup_radius", 0.8, 4.0), ("drops.lifetime", 30.0, 900.0),
        ("mining.speed", 0.5, 3.0), ("world.spawn_interval", 30.0, 900.0),
        ("world.spawn_distance", 8.0, 48.0),
    ];
    for (key, min, max) in floats { if !float_range(&values, key, min, max) { return false; } }
    int_range(&values, "world.entity_cap", 8, 128)
        && int_range(&values, "world.passive_cap", 1, 64)
        && int_range(&values, "drops.quantity", 1, 4)
}

/// Numeric dotted versions only; returns None for malformed or oversized input.
pub fn compare_versions(left: &str, right: &str) -> Option<i32> {
    fn parse(value: &str) -> Option<[u16; 3]> {
        let mut parts = value.split('.');
        let mut result = [0u16; 3];
        for slot in &mut result {
            let item = parts.next()?;
            if item.is_empty() || item.len() > 3 || !item.bytes().all(|b| b.is_ascii_digit()) {
                return None;
            }
            *slot = item.parse::<u16>().ok()?;
        }
        if parts.next().is_some() { return None; }
        Some(result)
    }
    let a = parse(left)?;
    let b = parse(right)?;
    for i in 0..3 {
        if a[i] < b[i] { return Some(-1); }
        if a[i] > b[i] { return Some(1); }
    }
    Some(0)
}

#[cfg(test)]
mod tests {
    use super::*;
    const VALID: &[u8] = b"id=fauna_pack\nname=Fauna Pack\nversion=1\nenabled=false\nspawn.sheep=4\nplayer.speed=1.0\n";
    #[test] fn accepts_valid_legacy_data_mod() { assert!(validate_mod_data(VALID)); }
    #[test] fn rejects_unknown_keys_and_duplicate_keys() {
        assert!(!validate_mod_data(b"id=fauna_pack\nname=Fauna\nversion=1\nenabled=false\nscript=run.sh\n"));
        assert!(!validate_mod_data(b"id=fauna_pack\nid=other\nname=Fauna\nversion=1\nenabled=false\n"));
    }
    #[test] fn rejects_out_of_range_and_non_finite_values() {
        assert!(!validate_mod_data(b"id=fauna_pack\nname=Fauna\nversion=1\nenabled=false\nplayer.speed=NaN\n"));
        assert!(!validate_mod_data(b"id=fauna_pack\nname=Fauna\nversion=1\nenabled=false\nspawn.sheep=25\n"));
    }
    #[test] fn accepts_unicode_names_with_java_compatible_length_counting() {
        let data = "id=fauna_pack\\nname=🐉🐉🐉🐉🐉🐉🐉🐉🐉🐉🐉🐉\\nversion=1\\nenabled=false\\n";
        assert!(validate_mod_data(data.as_bytes()));
    }
    #[test] fn compares_semantic_numeric_versions() {
        assert_eq!(compare_versions("1.10.0", "1.9.9"), Some(1));
        assert_eq!(compare_versions("2.0.0", "2.0.0"), Some(0));
        assert_eq!(compare_versions("2.0", "2.0.0"), None);
        assert_eq!(compare_versions("1.x", "1.0"), None);
    }
}
