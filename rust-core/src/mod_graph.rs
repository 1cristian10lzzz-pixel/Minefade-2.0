//! Deterministic dependency/conflict resolution for installed data-only mods.
//!
//! Input is a bounded line protocol so Android can adapt existing JSON manifests
//! without allowing Java to decide activation order.

use std::collections::HashMap;

const MAX_INPUT: usize = 128 * 1024;
const MAX_MODS: usize = 256;
const MAX_EDGES: usize = 2048;
const MAX_LINES: usize = 4096;

pub const ISSUE_DUPLICATE_ID: u32 = 1;
pub const ISSUE_MISSING_DEPENDENCY: u32 = 2;
pub const ISSUE_DISABLED_DEPENDENCY: u32 = 4;
pub const ISSUE_VERSION_TOO_OLD: u32 = 8;
pub const ISSUE_CONFLICT: u32 = 16;
pub const ISSUE_CYCLE: u32 = 32;
pub const ISSUE_INVALID_DEPENDENCY: u32 = 64;

#[derive(Clone, Debug)]
struct Node {
    id: String,
    version: String,
    enabled: bool,
    dependencies: Vec<(String, String)>,
    conflicts: Vec<String>,
    issues: u32,
}

impl Node {
    fn new(id: String, version: String, enabled: bool) -> Self {
        Self { id, version, enabled, dependencies: Vec::new(), conflicts: Vec::new(), issues: 0 }
    }
}

fn valid_id(value: &str) -> bool {
    let b = value.as_bytes();
    (2..=64).contains(&b.len())
        && b[0].is_ascii_lowercase()
        && b.iter().all(|c| c.is_ascii_lowercase() || c.is_ascii_digit() || matches!(*c, b'_' | b'.' | b'-'))
}

fn normalize_version(value: &str) -> Option<String> {
    let parts: Vec<_> = value.split('.').collect();
    if parts.is_empty() || parts.len() > 3 || parts.iter().any(|p| {
        p.is_empty() || p.len() > 3 || !p.bytes().all(|b| b.is_ascii_digit())
    }) { return None; }
    let mut normalized = parts.iter().map(|p| (*p).to_owned()).collect::<Vec<_>>();
    while normalized.len() < 3 { normalized.push("0".to_owned()); }
    Some(normalized.join("."))
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct GraphResult {
    pub order: Vec<usize>,
    pub issues: Vec<u32>,
}

pub fn resolve_records(input: &[u8]) -> Option<GraphResult> {
    if input.is_empty() || input.len() > MAX_INPUT { return None; }
    let text = std::str::from_utf8(input).ok()?;
    let mut nodes: Vec<Node> = Vec::new();
    let mut index: HashMap<String, usize> = HashMap::new();
    let mut pending_dependencies: Vec<(String, String, String)> = Vec::new();
    let mut pending_conflicts: Vec<(String, String)> = Vec::new();
    let mut line_count = 0usize;

    for raw in text.lines() {
        line_count += 1;
        if line_count > MAX_LINES { return None; }
        let line = raw.trim();
        if line.is_empty() { continue; }
        let fields: Vec<&str> = line.split('|').collect();
        match fields.as_slice() {
            ["mod", id, version, enabled] => {
                if nodes.len() >= MAX_MODS || !valid_id(id) || normalize_version(version).is_none()
                    || !matches!(*enabled, "true" | "false") { return None; }
                let node_index = nodes.len();
                if let Some(previous) = index.get(*id).copied() {
                    nodes[previous].issues |= ISSUE_DUPLICATE_ID;
                } else {
                    index.insert((*id).to_owned(), node_index);
                }
                nodes.push(Node::new((*id).to_owned(), normalize_version(version)?, *enabled == "true"));
            }
            ["dep", source, target, minimum] => {
                if !valid_id(source) || !valid_id(target) || normalize_version(minimum).is_none()
                    || pending_dependencies.len() >= MAX_EDGES { return None; }
                pending_dependencies.push(((*source).to_owned(), (*target).to_owned(), normalize_version(minimum)?));
            }
            ["conflict", source, target] => {
                if !valid_id(source) || !valid_id(target) || pending_conflicts.len() >= MAX_EDGES {
                    return None;
                }
                pending_conflicts.push(((*source).to_owned(), (*target).to_owned()));
            }
            _ => return None,
        }
    }

    for (source, target, minimum) in pending_dependencies {
        let Some(source_index) = index.get(&source).copied() else { return None; };
        nodes[source_index].dependencies.push((target, minimum));
    }
    for (source, target) in pending_conflicts {
        let Some(source_index) = index.get(&source).copied() else { return None; };
        nodes[source_index].conflicts.push(target);
    }

    // Mark every duplicate instance, not just the later record.
    for i in 0..nodes.len() {
        for j in (i + 1)..nodes.len() {
            if nodes[i].id == nodes[j].id {
                nodes[i].issues |= ISSUE_DUPLICATE_ID;
                nodes[j].issues |= ISSUE_DUPLICATE_ID;
            }
        }
    }

    let mut outgoing: Vec<Vec<usize>> = vec![Vec::new(); nodes.len()];
    let mut indegree = vec![0usize; nodes.len()];
    for source in 0..nodes.len() {
        if !nodes[source].enabled || nodes[source].issues != 0 { continue; }
        let dependencies = nodes[source].dependencies.clone();
        for (target_id, minimum) in dependencies {
            let Some(target) = index.get(&target_id).copied() else {
                nodes[source].issues |= ISSUE_MISSING_DEPENDENCY;
                continue;
            };
            if nodes[target].issues != 0 {
                nodes[source].issues |= ISSUE_INVALID_DEPENDENCY;
                continue;
            }
            if !nodes[target].enabled {
                nodes[source].issues |= ISSUE_DISABLED_DEPENDENCY;
                continue;
            }
            if crate::mods::compare_versions(&nodes[target].version, &minimum).unwrap_or(-1) < 0 {
                nodes[source].issues |= ISSUE_VERSION_TOO_OLD;
                continue;
            }
            outgoing[target].push(source);
            indegree[source] += 1;
        }
        let conflicts = nodes[source].conflicts.clone();
        for target_id in conflicts {
            if let Some(target) = index.get(&target_id).copied() {
                if nodes[target].enabled {
                    nodes[source].issues |= ISSUE_CONFLICT;
                    nodes[target].issues |= ISSUE_CONFLICT;
                }
            }
        }
    }

    // Remove edges that lead to nodes rejected by validation/conflict checks.
    for source in 0..nodes.len() {
        if nodes[source].issues != 0 { continue; }
        let dependencies = nodes[source].dependencies.clone();
        for (target_id, _) in dependencies {
            if let Some(target) = index.get(&target_id).copied() {
                if nodes[target].issues != 0 {
                    nodes[source].issues |= ISSUE_INVALID_DEPENDENCY;
                    break;
                }
            }
        }
    }
    for source in 0..nodes.len() {
        if nodes[source].issues != 0 {
            for target in 0..outgoing.len() {
                outgoing[target].retain(|&dependent| dependent != source);
            }
        }
    }
    indegree.fill(0);
    for edges in &outgoing {
        for &dependent in edges { indegree[dependent] += 1; }
    }

    let mut ready: Vec<usize> = (0..nodes.len())
        .filter(|&i| nodes[i].enabled && nodes[i].issues == 0 && indegree[i] == 0)
        .collect();
    ready.sort_unstable();
    let mut order = Vec::new();
    while !ready.is_empty() {
        let current = ready.remove(0);
        order.push(current);
        for &dependent in &outgoing[current] {
            indegree[dependent] = indegree[dependent].saturating_sub(1);
            if indegree[dependent] == 0 && nodes[dependent].issues == 0 {
                ready.push(dependent);
                ready.sort_unstable();
            }
        }
    }
    for i in 0..nodes.len() {
        if nodes[i].enabled && nodes[i].issues == 0 && !order.contains(&i) {
            nodes[i].issues |= ISSUE_CYCLE;
        }
    }
    // Dependents of cyclic nodes cannot be activated either.
    let mut changed = true;
    while changed {
        changed = false;
        for i in 0..nodes.len() {
            if !nodes[i].enabled || nodes[i].issues != 0 { continue; }
            if nodes[i].dependencies.iter().any(|(id, _)| {
                index.get(id).map(|&j| nodes[j].issues != 0).unwrap_or(true)
            }) {
                nodes[i].issues |= ISSUE_INVALID_DEPENDENCY;
                changed = true;
            }
        }
    }
    order.retain(|&i| nodes[i].issues == 0);
    Some(GraphResult {
        order,
        issues: nodes.iter().map(|node| node.issues).collect(),
    })
}

/// C ABI: returns number of ordered enabled mods, -1 for malformed input,
/// or -2 when the caller-provided output buffers are too small/invalid.
pub unsafe fn resolve_records_ffi(
    input: *const u8, length: usize,
    order_out: *mut i32, order_capacity: u32,
    issues_out: *mut u32, issues_capacity: u32,
) -> i32 {
    if input.is_null() || order_out.is_null() || issues_out.is_null() || length == 0 || length > MAX_INPUT {
        return -1;
    }
    let bytes = core::slice::from_raw_parts(input, length);
    let Some(result) = resolve_records(bytes) else { return -1; };
    if (order_capacity as usize) < result.issues.len() || (issues_capacity as usize) < result.issues.len() {
        return -2;
    }
    let order = core::slice::from_raw_parts_mut(order_out, order_capacity as usize);
    let issues = core::slice::from_raw_parts_mut(issues_out, issues_capacity as usize);
    for (slot, &index) in order.iter_mut().zip(result.order.iter()) {
        *slot = index as i32;
    }
    for (slot, &flags) in issues.iter_mut().zip(result.issues.iter()) {
        *slot = flags;
    }
    result.order.len() as i32
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn dependency_order_is_topological_and_deterministic() {
        let input = b"mod|app|1.0.0|true\nmod|base|2.0.0|true\ndep|app|base|1.5.0\n";
        let result = resolve_records(input).unwrap();
        assert_eq!(result.order, vec![1, 0]);
        assert_eq!(result.issues, vec![0, 0]);
    }

    #[test]
    fn normalizes_legacy_mod_versions() {
        let input = b"mod|legacy|1|true\\nmod|addon|1.0|true\\ndep|addon|legacy|1.0.0\\n";
        let result = resolve_records(input).unwrap();
        assert_eq!(result.order, vec![0, 1]);
        assert_eq!(result.issues, vec![0, 0]);
    }

    #[test]
    fn detects_missing_disabled_and_old_dependencies() {
        let input = b"mod|a_mod|1.0.0|true\nmod|b_mod|1.0.0|false\nmod|c_mod|1.0.0|true\ndep|a_mod|missing|1.0.0\ndep|c_mod|b_mod|1.0.0\n";
        let result = resolve_records(input).unwrap();
        assert_ne!(result.issues[0] & ISSUE_MISSING_DEPENDENCY, 0);
        assert_ne!(result.issues[2] & ISSUE_DISABLED_DEPENDENCY, 0);
    }

    #[test]
    fn detects_version_floor_conflicts_and_duplicate_ids() {
        let input = b"mod|core|1.0.0|true\nmod|addon|1.0.0|true\nmod|addon|1.1.0|false\ndep|addon|core|2.0.0\nconflict|core|addon\n";
        let result = resolve_records(input).unwrap();
        assert_ne!(result.issues[0] & ISSUE_CONFLICT, 0);
        assert_ne!(result.issues[1] & ISSUE_DUPLICATE_ID, 0);
        assert_ne!(result.issues[2] & ISSUE_DUPLICATE_ID, 0);
    }

    #[test]
    fn rejects_dependency_version_below_minimum() {
        let input = b"mod|base|1.2.0|true\\nmod|addon|1.0.0|true\\ndep|addon|base|1.3.0\\n";
        let result = resolve_records(input).unwrap();
        assert_ne!(result.issues[1] & ISSUE_VERSION_TOO_OLD, 0);
    }

    #[test]
    fn detects_dependency_cycles() {
        let input = b"mod|alpha|1.0.0|true\nmod|beta|1.0.0|true\ndep|alpha|beta|1.0.0\ndep|beta|alpha|1.0.0\n";
        let result = resolve_records(input).unwrap();
        assert_ne!(result.issues[0] & ISSUE_CYCLE, 0);
        assert_ne!(result.issues[1] & ISSUE_CYCLE, 0);
        assert!(result.order.is_empty());
    }

    #[test]
    fn rejects_malformed_or_oversized_records() {
        assert!(resolve_records(b"mod|bad id|1.0.0|true").is_none());
        assert!(resolve_records(&vec![b'x'; MAX_INPUT + 1]).is_none());
    }
}
