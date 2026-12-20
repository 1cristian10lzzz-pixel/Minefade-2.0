//! Deterministic LAN packet validation and remote-player interpolation.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct PlayerState {
    pub x: f32, pub y: f32, pub z: f32,
    pub yaw: f32, pub move_x: f32, pub move_y: f32,
}

pub fn validate_player_state(id: i32, state: PlayerState) -> bool {
    (0..=1_000_000).contains(&id)
        && state.x.is_finite() && state.y.is_finite() && state.z.is_finite()
        && state.yaw.is_finite() && state.move_x.is_finite() && state.move_y.is_finite()
        && state.x.abs() <= 1_000_000.0 && state.z.abs() <= 1_000_000.0
        && (-128.0..=1024.0).contains(&state.y)
        && state.move_x.abs() <= 1.5 && state.move_y.abs() <= 1.5
        && state.yaw.abs() <= 1_000_000.0
}

pub fn validate_block_edit(x: i32, y: i32, z: i32, block_id: i32) -> bool {
    (-1_000_000..=1_000_000).contains(&x) && (-1_000_000..=1_000_000).contains(&z)
        && (0..96).contains(&y) && (0..=65_535).contains(&block_id)
}

pub fn interpolate(a: PlayerState, b: PlayerState, alpha: f32) -> PlayerState {
    let t = if alpha.is_finite() { alpha.clamp(0.0, 1.0) } else { 0.0 };
    let mut yaw_delta = b.yaw - a.yaw;
    let two_pi = core::f32::consts::PI * 2.0;
    while yaw_delta > core::f32::consts::PI { yaw_delta -= two_pi; }
    while yaw_delta < -core::f32::consts::PI { yaw_delta += two_pi; }
    PlayerState {
        x: a.x + (b.x - a.x) * t,
        y: a.y + (b.y - a.y) * t,
        z: a.z + (b.z - a.z) * t,
        yaw: a.yaw + yaw_delta * t,
        move_x: a.move_x + (b.move_x - a.move_x) * t,
        move_y: a.move_y + (b.move_y - a.move_y) * t,
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test] fn validates_player_bounds_and_finite_values() {
        let valid = PlayerState { x: 10.0, y: 64.0, z: -4.0, yaw: 3.0, move_x: 1.0, move_y: 0.0 };
        assert!(validate_player_state(1, valid));
        assert!(!validate_player_state(-1, valid));
        assert!(!validate_player_state(1, PlayerState { x: f32::NAN, ..valid }));
        assert!(!validate_player_state(1, PlayerState { y: 2048.0, ..valid }));
    }
    #[test] fn validates_block_edits() {
        assert!(validate_block_edit(-100, 95, 100, 65535));
        assert!(!validate_block_edit(0, 96, 0, 1));
        assert!(!validate_block_edit(0, 1, 0, 65536));
    }
    #[test] fn interpolates_shortest_yaw_path() {
        let a = PlayerState { yaw: 3.0, ..PlayerState::default() };
        let b = PlayerState { yaw: -3.0, x: 10.0, ..PlayerState::default() };
        let mid = interpolate(a, b, 0.5);
        assert!(mid.yaw.abs() > 3.0);
        assert!((mid.x - 5.0).abs() < 0.001);
    }
}
