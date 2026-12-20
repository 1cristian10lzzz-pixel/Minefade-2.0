//! Bounded local A* navigation for mobile entity steering.
//! The search is deliberately limited to a 5x5 neighbourhood (25 nodes) and
//! rejects diagonal corner cutting, keeping per-entity work predictable.

const SIDE: i32 = 5;
const START: (i32, i32) = (2, 2);
// Keep the historical diagonal step cost to preserve existing steering tie-breaks.
#[allow(clippy::approx_constant)]
const DIRECTIONS: [(i32, i32, f32); 8] = [
    (1, 0, 1.0), (1, 1, 1.4142135), (0, 1, 1.0), (-1, 1, 1.4142135),
    (-1, 0, 1.0), (-1, -1, 1.4142135), (0, -1, 1.0), (1, -1, 1.4142135),
];

#[inline]
fn index(x: i32, z: i32) -> usize { (z * SIDE + x) as usize }
#[inline]
fn blocked(mask: u32, x: i32, z: i32) -> bool {
    x < 0 || z < 0 || x >= SIDE || z >= SIDE || (mask & (1u32 << index(x, z))) != 0
}
// Match the diagonal cost above; changing this rounding can alter chosen paths.
#[allow(clippy::approx_constant)]
#[inline]
fn heuristic(x: i32, z: i32, gx: i32, gz: i32) -> f32 {
    let dx = (gx - x).abs() as f32;
    let dz = (gz - z).abs() as f32;
    dx.max(dz) + (1.4142135 - 1.0) * dx.min(dz)
}

/// Finds the first cell step from the fixed centre (2,2) to a local goal.
/// Returns None for invalid/blocked goals or when no safe path exists.
pub fn find_step(goal_x: i32, goal_z: i32, blocked_mask: u32) -> Option<(i32, i32)> {
    if !(0..SIDE).contains(&goal_x) || !(0..SIDE).contains(&goal_z)
        || (goal_x == START.0 && goal_z == START.1)
        || blocked(blocked_mask, START.0, START.1)
        || blocked(blocked_mask, goal_x, goal_z) { return None; }

    let mut costs = [f32::INFINITY; 25];
    let mut parents = [usize::MAX; 25];
    let mut closed = [false; 25];
    let start = index(START.0, START.1);
    let goal = index(goal_x, goal_z);
    costs[start] = 0.0;

    // At most 25 expansions: no unbounded heap or frame-time-dependent search.
    for _ in 0..25 {
        let mut current = usize::MAX;
        let mut best_score = f32::INFINITY;
        for z in 0..SIDE { for x in 0..SIDE {
            let i = index(x, z);
            if !closed[i] && costs[i].is_finite() {
                let score = costs[i] + heuristic(x, z, goal_x, goal_z);
                if score < best_score { best_score = score; current = i; }
            }
        }}
        if current == usize::MAX { break; }
        if current == goal {
            let mut cursor = goal;
            while parents[cursor] != start {
                cursor = parents[cursor];
                if cursor == usize::MAX { return None; }
            }
            let sx = (cursor % SIDE as usize) as i32 - START.0;
            let sz = (cursor / SIDE as usize) as i32 - START.1;
            return Some((sx, sz));
        }
        closed[current] = true;
        let cx = (current % SIDE as usize) as i32;
        let cz = (current / SIDE as usize) as i32;
        for (dx, dz, step_cost) in DIRECTIONS {
            let nx = cx + dx; let nz = cz + dz;
            if blocked(blocked_mask, nx, nz) { continue; }
            // Prevent squeezing diagonally between two solid blocks.
            if dx != 0 && dz != 0
                && (blocked(blocked_mask, cx + dx, cz) || blocked(blocked_mask, cx, cz + dz)) { continue; }
            let next = index(nx, nz);
            if closed[next] { continue; }
            let candidate = costs[current] + step_cost;
            if candidate < costs[next] {
                costs[next] = candidate;
                parents[next] = current;
            }
        }
    }
    None
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn routes_around_a_wall_with_a_gap() {
        let mut mask = 0u32;
        for z in 0..4 { if z != 3 { mask |= 1 << index(3, z); } }
        assert_eq!(find_step(4, 2, mask), Some((0, 1)));
    }
    #[test]
    fn never_cuts_diagonal_corners() {
        let mask = (1 << index(3, 2)) | (1 << index(2, 3));
        let step = find_step(3, 3, mask).expect("route should go around the corner");
        assert_ne!(step, (1, 1));
    }
    #[test]
    fn rejects_blocked_goal_and_invalid_coordinates() {
        assert_eq!(find_step(4, 4, 1 << index(4, 4)), None);
        assert_eq!(find_step(5, 1, 0), None);
        assert_eq!(find_step(2, 2, 0), None);
    }
    #[test]
    fn chooses_direct_diagonal_when_clear() {
        assert_eq!(find_step(4, 4, 0), Some((1, 1)));
    }
}
