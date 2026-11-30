//! Contract tests for the Minefade Rust game core.

use minefade_core::{
    minefade_core_abi_version, minefade_inventory_add, minefade_inventory_can_add,
    minefade_player_compute_pose, minefade_player_jump, minefade_player_rotate,
    minefade_player_set_movement, MfPlayerPose, MfPlayerState,
};

#[test]
fn abi_is_stable() {
    assert_eq!(minefade_core_abi_version(), 2);
}

#[test]
fn inventory_is_atomic_and_normalizes_stacks() {
    let mut slots = [2008u32, 0, 0, 0];
    unsafe {
        assert_eq!(minefade_inventory_can_add(slots.as_ptr(), 4, 2, 60, 64), 1);
        assert_eq!(minefade_inventory_add(slots.as_mut_ptr(), 4, 2, 60, 64), 1);
    }
    assert_eq!(slots[0], 2064);
    assert_eq!(slots[1], 2004);
}

#[test]
fn player_contract_is_bounded_and_pose_is_clean_when_disabled() {
    let mut state = MfPlayerState { x: 1.0, y: 2.0, z: 1.0, grounded: 1, ..Default::default() };
    unsafe { minefade_player_set_movement(&mut state, 3.0, 4.0); }
    let length = (state.movement_x * state.movement_x + state.movement_y * state.movement_y).sqrt();
    assert!((length - 1.0).abs() < 0.0001);

    unsafe { minefade_player_rotate(&mut state, 100_000.0, 100_000.0); }
    assert!(state.yaw.is_finite() && (-std::f32::consts::PI..=std::f32::consts::PI).contains(&state.yaw));
    assert!((-1.35..=1.35).contains(&state.pitch));

    unsafe { minefade_player_jump(&mut state); }
    assert_eq!(state.grounded, 0);

    let mut pose = MfPlayerPose::default();
    unsafe { minefade_player_compute_pose(&state, 2, 0, &mut pose); }
    assert_eq!(pose, MfPlayerPose::default());
}
