//! Deterministic, bounded fluid-cell simulation shared by Android and tests.
//!
//! Legacy block IDs are deliberately retained: 8/9 are flowing/source water,
//! 10/11 are flowing/source lava, 4 is cobblestone and 63 is obsidian.
//! The kernel does not own world storage; C++ supplies a stable neighborhood
//! snapshot and commits the returned edits through VoxelWorld::SetBlock.

pub const AIR: u16 = 0;
pub const COBBLESTONE: u16 = 4;
pub const FLOWING_WATER: u16 = 8;
pub const WATER_SOURCE: u16 = 9;
pub const FLOWING_LAVA: u16 = 10;
pub const LAVA_SOURCE: u16 = 11;
pub const OBSIDIAN: u16 = 63;

#[inline]
fn water(id: u16) -> bool { id == FLOWING_WATER || id == WATER_SOURCE }
#[inline]
fn lava(id: u16) -> bool { id == FLOWING_LAVA || id == LAVA_SOURCE }
#[inline]
fn source_water(id: u16) -> bool { id == WATER_SOURCE }
#[inline]
fn source_lava(id: u16) -> bool { id == LAVA_SOURCE }

/// Computes one cell from an immutable six-neighbour snapshot.
/// Horizontal spread is source-only and requires a supporting floor; vertical
/// flow can continue through flowing cells. This intentionally avoids inventing
/// fluid levels in old MFVOX saves, whose fluid blocks have no level metadata.
pub fn next_cell(
    center: u16,
    above: u16,
    below_solid: bool,
    north: u16,
    east: u16,
    south: u16,
    west: u16,
) -> u16 {
    let neighbors = [north, east, south, west];

    if lava(center) && neighbors.iter().any(|id| water(*id)) {
        return if center == LAVA_SOURCE { OBSIDIAN } else { COBBLESTONE };
    }

    if center != AIR {
        return center;
    }

    if water(above) { return FLOWING_WATER; }
    if lava(above) { return FLOWING_LAVA; }
    if !below_solid { return AIR; }

    let has_water = neighbors.iter().any(|id| source_water(*id));
    let has_lava = neighbors.iter().any(|id| source_lava(*id));
    match (has_water, has_lava) {
        (true, false) => FLOWING_WATER,
        (false, true) => FLOWING_LAVA,
        // Do not choose an arbitrary winner at a mixed-fluid boundary.
        _ => AIR,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn water_and_lava_fall_into_air_below_them() {
        assert_eq!(next_cell(AIR, WATER_SOURCE, false, AIR, AIR, AIR, AIR), FLOWING_WATER);
        assert_eq!(next_cell(AIR, FLOWING_LAVA, false, AIR, AIR, AIR, AIR), FLOWING_LAVA);
    }

    #[test]
    fn only_source_fluids_spread_sideways_over_a_floor() {
        assert_eq!(next_cell(AIR, AIR, true, WATER_SOURCE, AIR, AIR, AIR), FLOWING_WATER);
        assert_eq!(next_cell(AIR, AIR, true, LAVA_SOURCE, AIR, AIR, AIR), FLOWING_LAVA);
        assert_eq!(next_cell(AIR, AIR, true, FLOWING_WATER, AIR, AIR, AIR), AIR);
        assert_eq!(next_cell(AIR, AIR, false, WATER_SOURCE, AIR, AIR, AIR), AIR);
    }

    #[test]
    fn source_lava_reacts_to_water_as_obsidian_and_flowing_lava_as_cobblestone() {
        assert_eq!(next_cell(LAVA_SOURCE, AIR, false, WATER_SOURCE, AIR, AIR, AIR), OBSIDIAN);
        assert_eq!(next_cell(FLOWING_LAVA, AIR, false, AIR, FLOWING_WATER, AIR, AIR), COBBLESTONE);
    }

    #[test]
    fn mixed_sources_do_not_spread_into_the_same_air_cell() {
        assert_eq!(next_cell(AIR, AIR, true, WATER_SOURCE, LAVA_SOURCE, AIR, AIR), AIR);
    }

    #[test]
    fn existing_non_fluid_blocks_are_never_replaced() {
        assert_eq!(next_cell(1, WATER_SOURCE, false, AIR, AIR, AIR, AIR), 1);
    }
}
