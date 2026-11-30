//! Minefade world metadata model and validation.
//!
//! This module deliberately contains no Android APIs or filesystem access.
//! It can therefore validate, normalize and migrate world metadata on Android,
//! desktop tools and tests with identical rules.

use serde::{Deserialize, Serialize};

pub const SURVIVAL: u8 = 0;
pub const CREATIVE: u8 = 1;
pub const ADVENTURE: u8 = 2;

#[derive(Clone, Debug, Deserialize, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct WorldMetadata {
    pub id: String,
    pub name: String,
    pub seed: i64,
    pub game_mode: u8,
    pub allow_cheats: bool,
    pub starter_chest: bool,
    pub flat_world: bool,
    pub difficulty: u8,
    pub generate_structures: bool,
    pub multiplayer_enabled: bool,
    pub created_at: i64,
    pub last_played: i64,
}

impl WorldMetadata {
    pub fn normalize(mut self) -> Result<Self, String> {
        self.name = self.name.trim().chars().take(28).collect::<String>();
        if self.name.is_empty() {
            return Err("world name cannot be empty".into());
        }

        if self.id.trim().is_empty() {
            return Err("world id cannot be empty".into());
        }

        // Java/Android and the native voxel generator currently use a 32-bit seed.
        if self.seed < i32::MIN as i64 || self.seed > u32::MAX as i64 {
            return Err("seed is outside the supported 32-bit range".into());
        }

        self.game_mode = self.game_mode.min(ADVENTURE);
        self.difficulty = self.difficulty.min(3);
        self.created_at = self.created_at.max(0);
        self.last_played = self.last_played.max(0);
        Ok(self)
    }

    pub fn to_json(&self) -> Result<String, serde_json::Error> {
        serde_json::to_string_pretty(self)
    }

    pub fn from_json(input: &str) -> Result<Self, String> {
        let parsed: Self = serde_json::from_str(input)
            .map_err(|error| format!("invalid world metadata: {error}"))?;
        parsed.normalize()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn metadata() -> WorldMetadata {
        WorldMetadata {
            id: "legacy".into(),
            name: "  Mi mundo  ".into(),
            seed: 1234,
            game_mode: SURVIVAL,
            allow_cheats: false,
            starter_chest: true,
            flat_world: false,
            difficulty: 2,
            generate_structures: true,
            multiplayer_enabled: false,
            created_at: 100,
            last_played: 100,
        }
    }

    #[test]
    fn normalizes_name_mode_difficulty_and_round_trips_json() {
        let mut world = metadata();
        world.game_mode = 99;
        world.difficulty = 99;
        let normalized = world.normalize().unwrap();
        assert_eq!(normalized.name, "Mi mundo");
        assert_eq!(normalized.game_mode, ADVENTURE);
        assert_eq!(normalized.difficulty, 3);

        let json = normalized.to_json().unwrap();
        let restored = WorldMetadata::from_json(&json).unwrap();
        assert_eq!(restored, normalized);
    }

    #[test]
    fn rejects_empty_names_ids_and_out_of_range_seeds() {
        let mut empty = metadata();
        empty.name = "   ".into();
        assert!(empty.normalize().is_err());

        let mut no_id = metadata();
        no_id.id.clear();
        assert!(no_id.normalize().is_err());

        let mut bad_seed = metadata();
        bad_seed.seed = i64::from(u32::MAX) + 1;
        assert!(bad_seed.normalize().is_err());
    }
}
