//! Deterministic MFMod v1 dependency and load-order resolver.
use semver::{Version, VersionReq};
use serde::Deserialize;
use std::collections::{BTreeMap, BTreeSet};

const MAX_INPUT: usize = 1024 * 1024;
const MAX_PACKAGES: usize = 512;

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Package {
    id: String,
    version: String,
    #[serde(default)]
    dependencies: Vec<Dependency>,
    #[serde(default)]
    conflicts: Vec<String>,
    #[serde(default)]
    load_after: Vec<String>,
}
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Dependency {
    id: String,
    version: String,
    #[serde(default)]
    optional: bool,
}

pub fn resolve_load_order(json: &[u8]) -> Result<Vec<String>, String> {
    if json.is_empty() || json.len() > MAX_INPUT {
        return Err("Lista de mods vacía o supera 1 MiB.".into());
    }
    let packages: Vec<Package> = serde_json::from_slice(json)
        .map_err(|error| format!("Lista de mods inválida: {error}"))?;
    if packages.is_empty() || packages.len() > MAX_PACKAGES {
        return Err("Cantidad de mods fuera del límite (1–512).".into());
    }

    let mut by_id = BTreeMap::new();
    for package in packages {
        if !valid_id(&package.id) {
            return Err(format!("ID de mod inválido: {}", package.id));
        }
        let version = Version::parse(&package.version)
            .map_err(|_| format!("SemVer inválida en {}", package.id))?;
        if by_id.insert(package.id.clone(), (version, package)).is_some() {
            return Err("Hay IDs de mods duplicados.".into());
        }
    }

    let mut outgoing: BTreeMap<String, BTreeSet<String>> =
        by_id.keys().map(|id| (id.clone(), BTreeSet::new())).collect();
    let mut indegree: BTreeMap<String, usize> =
        by_id.keys().map(|id| (id.clone(), 0usize)).collect();

    for (id, (_, package)) in &by_id {
        let mut seen_dependencies = BTreeSet::new();
        for dependency in &package.dependencies {
            if !valid_id(&dependency.id) || dependency.id == id.as_str() || !seen_dependencies.insert(dependency.id.clone()) {
                return Err(format!("Dependencia inválida o duplicada en {id}."));
            }
            let Some((dependency_version, _)) = by_id.get(&dependency.id) else {
                if dependency.optional { continue; }
                return Err(format!("{id} necesita el mod {}.", dependency.id));
            };
            let requirement = VersionReq::parse(&dependency.version)
                .map_err(|_| format!("Rango de versión inválido para {}.", dependency.id))?;
            if !requirement.matches(dependency_version) {
                if dependency.optional { continue; }
                return Err(format!(
                    "{id} necesita {} {}, pero está instalada la versión {}.",
                    dependency.id, dependency.version, dependency_version
                ));
            }
            add_edge(&mut outgoing, &mut indegree, &dependency.id, id);
        }
        for conflict in &package.conflicts {
            if !valid_id(conflict) { return Err(format!("Conflicto inválido declarado por {id}.")); }
            if by_id.contains_key(conflict) {
                return Err(format!("{id} entra en conflicto con {conflict}."));
            }
        }
        for predecessor in &package.load_after {
            if !valid_id(predecessor) || predecessor == id {
                return Err(format!("load_after inválido en {id}."));
            }
            if by_id.contains_key(predecessor) {
                add_edge(&mut outgoing, &mut indegree, predecessor, id);
            }
        }
    }

    let mut ready: BTreeSet<String> = indegree.iter()
        .filter_map(|(id, degree)| if *degree == 0 { Some(id.clone()) } else { None })
        .collect();
    let mut ordered = Vec::with_capacity(by_id.len());
    while let Some(next) = ready.iter().next().cloned() {
        ready.remove(&next);
        ordered.push(next.clone());
        if let Some(children) = outgoing.get(&next) {
            for child in children {
                let degree = indegree.get_mut(child).expect("graph node exists");
                *degree -= 1;
                if *degree == 0 { ready.insert(child.clone()); }
            }
        }
    }
    if ordered.len() != by_id.len() {
        return Err("Dependencias o load_after forman un ciclo.".into());
    }
    Ok(ordered)
}

fn add_edge(
    outgoing: &mut BTreeMap<String, BTreeSet<String>>,
    indegree: &mut BTreeMap<String, usize>,
    from: &str,
    to: &str,
) {
    if from == to { return; }
    if outgoing.get_mut(from).expect("source exists").insert(to.to_owned()) {
        *indegree.get_mut(to).expect("target exists") += 1;
    }
}
fn valid_id(value: &str) -> bool {
    !value.is_empty() && value.len() <= 64
        && value.as_bytes()[0].is_ascii_lowercase()
        && value.bytes().all(|c| c.is_ascii_lowercase() || c.is_ascii_digit() || b"_.-".contains(&c))
}

/// C ABI: writes a JSON array of package IDs in deterministic load order.
/// Return 0 on success, 1 on invalid graph, 2 on invalid pointers/size, 3 if output is too small.
#[no_mangle]
pub unsafe extern "C" fn minefade_mod_resolve_v1(
    input: *const u8,
    input_length: usize,
    output: *mut u8,
    output_capacity: usize,
) -> u32 {
    if input.is_null() || output.is_null() || input_length == 0
        || input_length > MAX_INPUT || output_capacity == 0 {
        return 2;
    }
    let bytes = unsafe { std::slice::from_raw_parts(input, input_length) };
    let result = match resolve_load_order(bytes) {
        Ok(order) => serde_json::to_vec(&order).map_err(|error| error.to_string()),
        Err(error) => Err(error),
    };
    let encoded = match result {
        Ok(value) => value,
        Err(message) => message.into_bytes(),
    };
    if encoded.len() + 1 > output_capacity { return 3; }
    unsafe {
        std::ptr::copy_nonoverlapping(encoded.as_ptr(), output, encoded.len());
        *output.add(encoded.len()) = 0;
    }
    if encoded.first() == Some(&b'[') { 0 } else { 1 }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn resolves_dependencies_in_deterministic_order() {
        let input = br#"[
          {"id":"z_mod","version":"1.0.0","dependencies":[{"id":"base","version":">=1.0.0,<2.0.0"}]},
          {"id":"base","version":"1.2.0"},
          {"id":"alpha","version":"1.0.0"}
        ]"#;
        assert_eq!(resolve_load_order(input).unwrap(), vec!["alpha", "base", "z_mod"]);
    }

    #[test]
    fn rejects_missing_required_and_wrong_version_dependencies() {
        let missing = br#"[{"id":"mod_a","version":"1.0.0","dependencies":[{"id":"missing","version":"^1.0.0"}]}]"#;
        assert!(resolve_load_order(missing).unwrap_err().contains("necesita"));
        let wrong = br#"[
          {"id":"base","version":"0.9.0"},
          {"id":"mod_a","version":"1.0.0","dependencies":[{"id":"base","version":">=1.0.0"}]}
        ]"#;
        assert!(resolve_load_order(wrong).unwrap_err().contains("necesita"));
    }

    #[test]
    fn rejects_cycles_conflicts_and_duplicate_ids() {
        let cycle = br#"[
          {"id":"a_mod","version":"1.0.0","load_after":["b_mod"]},
          {"id":"b_mod","version":"1.0.0","load_after":["a_mod"]}
        ]"#;
        assert!(resolve_load_order(cycle).unwrap_err().contains("ciclo"));
        let conflict = br#"[
          {"id":"a_mod","version":"1.0.0","conflicts":["b_mod"]},
          {"id":"b_mod","version":"1.0.0"}
        ]"#;
        assert!(resolve_load_order(conflict).unwrap_err().contains("conflicto"));
        let duplicate = br#"[
          {"id":"a_mod","version":"1.0.0"},
          {"id":"a_mod","version":"1.1.0"}
        ]"#;
        assert!(resolve_load_order(duplicate).unwrap_err().contains("duplicados"));
    }

    #[test]
    fn optional_missing_dependency_does_not_block_load() {
        let input = br#"[
          {"id":"a_mod","version":"1.0.0","dependencies":[{"id":"optional_mod","version":"^1.0.0","optional":true}]}
        ]"#;
        assert_eq!(resolve_load_order(input).unwrap(), vec!["a_mod"]);
    }
}


#[cfg(test)]
mod extra_tests {
    use super::*;

    #[test]
    fn rejects_self_dependency() {
        let input = br#"[{"id":"a_mod","version":"1.0.0","dependencies":[{"id":"a_mod","version":"^1.0.0"}]}]"#;
        assert!(resolve_load_order(input).unwrap_err().contains("Dependencia inválida"));
    }

    #[test]
    fn resolver_rejects_oversized_input() {
        let input = vec![b' '; MAX_INPUT + 1];
        assert!(resolve_load_order(&input).unwrap_err().contains("1 MiB"));
    }
}


/// Returns whether a package declares a direct dependency on another package.
pub fn has_direct_dependency(json: &[u8], candidate_id: &str, dependency_id: &str) -> Result<bool, String> {
    if json.is_empty() || json.len() > MAX_INPUT
        || !valid_id(candidate_id) || !valid_id(dependency_id) {
        return Err("Consulta de dependencia inválida.".into());
    }
    let packages: Vec<Package> = serde_json::from_slice(json)
        .map_err(|error| format!("Lista de mods inválida: {error}"))?;
    let candidate = packages.iter().find(|package| package.id == candidate_id)
        .ok_or_else(|| format!("No se encontró el mod {candidate_id}."))?;
    Ok(candidate.dependencies.iter().any(|item| item.id == dependency_id))
}

/// C ABI: 1 = dependency exists; 0 = no dependency; 2 = invalid query.
#[no_mangle]
pub unsafe extern "C" fn minefade_mod_has_dependency_v1(
    input: *const u8,
    input_length: usize,
    candidate_id: *const u8,
    candidate_length: usize,
    dependency_id: *const u8,
    dependency_length: usize,
) -> u8 {
    if input.is_null() || candidate_id.is_null() || dependency_id.is_null()
        || input_length == 0 || input_length > MAX_INPUT || candidate_length == 0 || dependency_length == 0
        || candidate_length > 64 || dependency_length > 64 {
        return 2;
    }
    let input_bytes = unsafe { std::slice::from_raw_parts(input, input_length) };
    let candidate_bytes = unsafe { std::slice::from_raw_parts(candidate_id, candidate_length) };
    let dependency_bytes = unsafe { std::slice::from_raw_parts(dependency_id, dependency_length) };
    let candidate = match std::str::from_utf8(candidate_bytes) { Ok(value) => value, Err(_) => return 2 };
    let dependency = match std::str::from_utf8(dependency_bytes) { Ok(value) => value, Err(_) => return 2 };
    match has_direct_dependency(input_bytes, candidate, dependency) {
        Ok(true) => 1,
        Ok(false) => 0,
        Err(_) => 2,
    }
}

#[cfg(test)]
mod dependency_query_tests {
    use super::*;

    #[test]
    fn direct_dependency_query_matches_manifest_edges() {
        let input = br#"[
          {"id":"addon","version":"1.0.0","dependencies":[{"id":"base","version":"^1.0.0"}]},
          {"id":"base","version":"1.2.0"}
        ]"#;
        assert!(has_direct_dependency(input, "addon", "base").unwrap());
        assert!(!has_direct_dependency(input, "addon", "other").unwrap());
    }
}
