//! Minefade's portable game-simulation and animation core.
//!
//! The Android renderer and RmlUi integration remain in C++ because they bind
//! directly to GLES/RmlUi. Player motion, environment clocks and pose evaluation
//! live here and are exposed through a stable C ABI for the existing engine.

mod terrain;
mod mod_package;
mod mod_registry;
mod mod_content;

mod render;
mod lan;
mod fluid;
mod navigation;


/// Finds a safe first step in a bounded 5x5 navigation window. The start is
/// always the centre cell; blocked_mask is a row-major 25-bit occupancy map.
/// # Safety
/// Each non-null output pointer must be correctly aligned and point to one writable `i32` for the duration of the call. If both outputs are non-null, their locations must not overlap.
#[no_mangle]
pub unsafe extern "C" fn minefade_navigation_find_step(
    goal_x: i32, goal_z: i32, blocked_mask: u32,
    step_x: *mut i32, step_z: *mut i32,
) -> u8 {
    if step_x.is_null() || step_z.is_null() { return 0; }
    match navigation::find_step(goal_x, goal_z, blocked_mask) {
        Some((x, z)) => {
            unsafe { *step_x = x; *step_z = z; }
            1
        }
        None => 0,
    }
}

/// Computes a fluid cell from an immutable six-neighbour snapshot.
/// # Safety
/// A non-null `output` must point to one correctly aligned, writable `u16` for the duration of the call.
#[no_mangle]
pub unsafe extern "C" fn minefade_fluid_next_cell(
    center: u16, above: u16, below_solid: u8,
    north: u16, east: u16, south: u16, west: u16,
    output: *mut u16,
) -> u8 {
    let Some(output) = (unsafe { output.as_mut() }) else { return 0 };
    *output = fluid::next_cell(center, above, below_solid != 0, north, east, south, west);
    1
}

/// # Safety
/// Each non-null revision pointer must point to a correctly aligned, readable array of exactly five initialized `u64` values for the duration of the call.
#[no_mangle]
pub unsafe extern "C" fn minefade_render_mesh_revisions_match(
    captured: *const u64, current: *const u64,
) -> u8 {
    unsafe { render::render_mesh_revisions_match_ffi(captured, current) }
}

/// # Safety
/// If both pointers are non-null, `bounds` must reference six initialized `f32` values and `planes` must reference twenty-four initialized `f32` values, each correctly aligned and readable for the duration of the call.
#[no_mangle]
pub unsafe extern "C" fn minefade_render_aabb_visible(
    bounds: *const f32, planes: *const f32, frustum_valid: u8, margin: f32,
) -> u8 {
    unsafe { render::render_aabb_visible_ffi(bounds, planes, frustum_valid, margin) }
}

#[no_mangle]
pub extern "C" fn minefade_lan_validate_state(
    id: i32, x: f32, y: f32, z: f32, yaw: f32, move_x: f32, move_y: f32,
) -> u8 {
    lan::validate_player_state(id, lan::PlayerState { x, y, z, yaw, move_x, move_y }) as u8
}

#[no_mangle]
pub extern "C" fn minefade_lan_validate_block(x: i32, y: i32, z: i32, block_id: i32) -> u8 {
    lan::validate_block_edit(x, y, z, block_id) as u8
}

/// # Safety
/// Non-null `a` and `b` pointers must each reference six initialized `f32` values. A non-null `output` must reference six writable `f32` values. The output range must not overlap either input range.
#[no_mangle]
pub unsafe extern "C" fn minefade_lan_interpolate(
    a: *const f32, b: *const f32, alpha: f32, output: *mut f32,
) {
    if a.is_null() || b.is_null() || output.is_null() { return; }
    let av = unsafe { core::slice::from_raw_parts(a, 6) };
    let bv = unsafe { core::slice::from_raw_parts(b, 6) };
    let result = lan::interpolate(
        lan::PlayerState { x: av[0], y: av[1], z: av[2], yaw: av[3], move_x: av[4], move_y: av[5] },
        lan::PlayerState { x: bv[0], y: bv[1], z: bv[2], yaw: bv[3], move_x: bv[4], move_y: bv[5] },
        alpha,
    );
    let values = [result.x, result.y, result.z, result.yaw, result.move_x, result.move_y];
    unsafe { core::ptr::copy_nonoverlapping(values.as_ptr(), output, values.len()) };
}




/// Revalidates the complete installed MFMod v1 tree before runtime activation.
/// Returns 0 on success, 1 on integrity/schema failure, 2 on invalid arguments,
/// and 3 when the error message does not fit the supplied buffer.
/// # Safety
/// A non-null `root` must reference `root_length` readable bytes and a non-null `output` must reference `output_capacity` writable bytes. Both ranges must remain valid and correctly aligned for the duration of the call.
#[no_mangle]
pub unsafe extern "C" fn minefade_mod_verify_installed_v1(
    root: *const u8, root_length: usize,
    output: *mut u8, output_capacity: usize,
) -> u32 {
    if root.is_null() || output.is_null() || root_length == 0 || root_length > 4096
        || output_capacity == 0 { return 2; }
    let bytes = unsafe { core::slice::from_raw_parts(root, root_length) };
    let path = match core::str::from_utf8(bytes) { Ok(value) => value, Err(_) => return 2 };
    let result = mod_package::verify_installed_package(std::path::Path::new(path));
    let (message, status) = match result { Ok(()) => (Vec::new(), 0u32), Err(error) => (error.into_bytes(), 1u32) };
    if message.len() + 1 > output_capacity { return 3; }
    unsafe {
        if !message.is_empty() { core::ptr::copy_nonoverlapping(message.as_ptr(), output, message.len()); }
        *output.add(message.len()) = 0;
    }
    status
}

/// Revalidates every installed MFMod v3 file against manifest size/SHA-256.
/// Returns 0 on success, 1 on integrity/schema failure, 2 on invalid arguments,
/// and 3 when the error message does not fit the supplied buffer.
/// # Safety
/// Each non-null byte pointer must reference its corresponding readable input length or writable output capacity for the duration of the call. The input ranges must be initialized; `output` must be writable.
#[no_mangle]
pub unsafe extern "C" fn minefade_mod_verify_installed_v3(
    root: *const u8, root_length: usize,
    engine_version: *const u8, engine_version_length: usize,
    output: *mut u8, output_capacity: usize,
) -> u32 {
    if root.is_null() || engine_version.is_null() || output.is_null()
        || root_length == 0 || root_length > 4096
        || engine_version_length == 0 || engine_version_length > 64
        || output_capacity == 0 { return 2; }
    let bytes = unsafe { core::slice::from_raw_parts(root, root_length) };
    let path = match core::str::from_utf8(bytes) { Ok(value) => value, Err(_) => return 2 };
    let version_bytes = unsafe { core::slice::from_raw_parts(engine_version, engine_version_length) };
    let engine_version = match core::str::from_utf8(version_bytes) {
        Ok(value) => value,
        Err(_) => return 2,
    };
    let result = mod_package::verify_installed_v3_package(
        std::path::Path::new(path), engine_version
    );
    let (message, status) = match result {
        Ok(()) => (Vec::new(), 0u32),
        Err(error) => (error.into_bytes(), 1u32),
    };
    if message.len() + 1 > output_capacity { return 3; }
    unsafe {
        if !message.is_empty() { core::ptr::copy_nonoverlapping(message.as_ptr(), output, message.len()); }
        *output.add(message.len()) = 0;
    }
    status
}

/// Validates namespaced, declarative MFMod content before registry activation.
/// Returns 0 on success, 1 on invalid content, 2 on invalid arguments, 3 on short output.
/// # Safety
/// Each non-null input pointer must reference its corresponding readable byte length; `output` must reference `output_capacity` writable bytes. All ranges must remain valid for the duration of the call.
#[no_mangle]
pub unsafe extern "C" fn minefade_mod_validate_content_v1(
    mod_id: *const u8, mod_id_length: usize,
    input: *const u8, input_length: usize,
    output: *mut u8, output_capacity: usize,
) -> u32 {
    if mod_id.is_null() || input.is_null() || output.is_null()
        || mod_id_length == 0 || mod_id_length > 64
        || input_length == 0 || input_length > 4 * 1024 * 1024
        || output_capacity == 0 { return 2; }
    let id_bytes = unsafe { core::slice::from_raw_parts(mod_id, mod_id_length) };
    let json = unsafe { core::slice::from_raw_parts(input, input_length) };
    let namespace = match core::str::from_utf8(id_bytes) { Ok(value) => value, Err(_) => return 2 };
    let (encoded, status) = match mod_content::validate_content(namespace, json) {
        Ok(summary) => (serde_json::to_vec(&summary).unwrap_or_else(|_| b"{}".to_vec()), 0u32),
        Err(message) => (message.into_bytes(), 1u32),
    };
    if encoded.len() + 1 > output_capacity { return 3; }
    unsafe {
        core::ptr::copy_nonoverlapping(encoded.as_ptr(), output, encoded.len());
        *output.add(encoded.len()) = 0;
    }
    status
}



/// Resolves incoming damage with vanilla fallback armour and mod armour points.
#[no_mangle]
pub extern "C" fn minefade_combat_mitigate_damage(
    raw_damage: f32, mod_armor_protection: u32, equipped_pieces: u32,
) -> f32 {
    if !raw_damage.is_finite() || raw_damage <= 0.0 { return 0.0; }
    let factor = if mod_armor_protection > 0 {
        (1.0 - mod_armor_protection.min(20) as f32 / 25.0).max(0.25)
    } else {
        (1.0 - 0.08 * equipped_pieces.min(4) as f32).max(0.55)
    };
    (raw_damage * factor).clamp(0.0, 100.0)
}

use core::ffi::c_void;
use core::f32::consts::PI;

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct MfPlayerState {
    pub x: f32,
    pub y: f32,
    pub z: f32,
    pub yaw: f32,
    pub pitch: f32,
    pub vertical_velocity: f32,
    pub movement_x: f32,
    pub movement_y: f32,
    pub walk_phase: f32,
    pub animation_time: f32,
    pub grounded: u8,
    pub reserved: [u8; 3],
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct MfPlayerPose {
    pub left_arm_pitch: f32,
    pub right_arm_pitch: f32,
    pub left_leg_pitch: f32,
    pub right_leg_pitch: f32,
    pub torso_bob: f32,
    pub torso_pitch: f32,
    pub head_yaw: f32,
    pub head_pitch: f32,
    pub eyelid: f32,
    pub jump_amount: f32,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct MfPlayerActionState {
    pub kind: u8,
    pub flags: u8,
    pub reserved: [u8; 2],
    pub amount: f32,
    pub death_progress: f32,
    pub fall_amount: f32,
    pub landing_amount: f32,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct MfPlayerPoseV2 {
    pub base: MfPlayerPose,
    pub torso_roll: f32,
    pub left_arm_roll: f32,
    pub right_arm_roll: f32,
    pub weapon_pitch: f32,
    pub hit_window: f32,
    pub foot_lift: f32,
    pub crouch_amount: f32,
    pub sprint_amount: f32,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct MfEntityState {
    pub x: f32,
    pub y: f32,
    pub z: f32,
    pub phase: f32,
    pub speed: f32,
    pub kind: i32,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct MfEntityPose {
    pub front_left_leg_pitch: f32,
    pub front_right_leg_pitch: f32,
    pub rear_left_leg_pitch: f32,
    pub rear_right_leg_pitch: f32,
    pub body_bob: f32,
    pub head_pitch: f32,
    pub head_yaw: f32,
    pub tail_yaw: f32,
    pub left_wing_roll: f32,
    pub right_wing_roll: f32,
    pub eyelid: f32,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct MfEnvironmentState {
    pub time_of_day: f32,
    pub daylight: f32,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct MfDroppedItemState {
    pub x: f32,
    pub y: f32,
    pub z: f32,
    pub velocity_x: f32,
    pub velocity_y: f32,
    pub velocity_z: f32,
    pub age: f32,
}

pub type MfIsSolidCallback =
    Option<unsafe extern "C" fn(i32, i32, i32, *mut c_void) -> u8>;
pub type MfSurfaceHeightCallback =
    Option<unsafe extern "C" fn(i32, i32, *mut c_void) -> i32>;

const BODY_RADIUS: f32 = 0.29;
const BODY_HEIGHT: f32 = 1.80;

#[inline]
fn finite_or(value: f32, fallback: f32) -> f32 {
    if value.is_finite() { value } else { fallback }
}

#[inline]
fn floor_i32(value: f32) -> i32 {
    value.floor() as i32
}

#[inline]
fn normalize_movement(x: f32, y: f32) -> (f32, f32) {
    let mut x = finite_or(x, 0.0).clamp(-1.0, 1.0);
    let mut y = finite_or(y, 0.0).clamp(-1.0, 1.0);
    let length = (x * x + y * y).sqrt();
    if length > 1.0 {
        x /= length;
        y /= length;
    }
    (x, y)
}

#[inline]
unsafe fn cell_is_solid(
    callback: MfIsSolidCallback,
    user_data: *mut c_void,
    x: i32,
    y: i32,
    z: i32,
) -> bool {
    match callback {
        Some(check) => unsafe { check(x, y, z, user_data) != 0 },
        None => false,
    }
}

#[inline]
unsafe fn collides_at(
    callback: MfIsSolidCallback,
    user_data: *mut c_void,
    x: f32,
    y: f32,
    z: f32,
) -> bool {
    if !x.is_finite() || !y.is_finite() || !z.is_finite() {
        return true;
    }

    let min_x = floor_i32(x - BODY_RADIUS);
    let max_x = floor_i32(x + BODY_RADIUS);
    let min_z = floor_i32(z - BODY_RADIUS);
    let max_z = floor_i32(z + BODY_RADIUS);
    let min_y = floor_i32(y + 0.06);
    let max_y = floor_i32(y + BODY_HEIGHT - 0.06);

    for block_y in min_y..=max_y {
        for block_z in min_z..=max_z {
            for block_x in min_x..=max_x {
                if unsafe { cell_is_solid(callback, user_data, block_x, block_y, block_z) } {
                    return true;
                }
            }
        }
    }
    false
}

#[inline]
fn quality_scale(quality: u8) -> f32 {
    match quality {
        0 => 0.58,
        1 => 0.82,
        _ => 1.0,
    }
}

#[no_mangle]
pub extern "C" fn minefade_core_abi_version() -> u32 {
    5
}

/// Check that an encoded inventory can accept an item without mutating it.
/// Each non-empty slot stores item_id * 1000 + quantity.
/// # Safety
/// A non-null `counts` pointer must reference at least `slot_count` initialized, correctly aligned `u32` values that remain readable for the duration of the call.
#[no_mangle]
pub unsafe extern "C" fn minefade_inventory_can_add(
    counts: *const u32,
    slot_count: u32,
    item_id: u16,
    amount: u16,
    stack_limit: u16,
) -> u8 {
    if counts.is_null() || item_id == 0 || amount == 0 || slot_count == 0 {
        return 0;
    }
    let counts = unsafe { core::slice::from_raw_parts(counts, slot_count as usize) };
    let maximum = if stack_limit == 0 { 64u32 } else { (stack_limit as u32).min(999) };
    if maximum == 0 { return 0; }
    let mut remaining = amount as u32;
    for encoded in counts.iter().copied() {
        if encoded == 0 || encoded / 1000 != item_id as u32 { continue; }
        let quantity = encoded % 1000;
        if quantity < maximum {
            remaining = remaining.saturating_sub(maximum.saturating_sub(quantity).min(remaining));
        }
        if remaining == 0 { return 1; }
    }
    for encoded in counts.iter().copied() {
        if encoded == 0 {
            remaining = remaining.saturating_sub(maximum.min(remaining));
        }
        if remaining == 0 { return 1; }
    }
    0
}

/// # Safety
/// A non-null `counts` pointer must reference at least `slot_count` correctly aligned, writable `u32` values for the duration of the call.
#[no_mangle]
pub unsafe extern "C" fn minefade_inventory_add(
    counts: *mut u32,
    slot_count: u32,
    item_id: u16,
    amount: u16,
    stack_limit: u16,
) -> u8 {
    if unsafe { minefade_inventory_can_add(counts, slot_count, item_id, amount, stack_limit) } == 0 {
        return 0;
    }
    if counts.is_null() || slot_count == 0 { return 0; }
    let slots = unsafe { core::slice::from_raw_parts_mut(counts, slot_count as usize) };
    let maximum = if stack_limit == 0 { 64u32 } else { (stack_limit as u32).min(999) };
    let item = item_id as u32;
    let mut remaining = amount as u32;
    for encoded in slots.iter_mut() {
        if *encoded == 0 || *encoded / 1000 != item { continue; }
        let quantity = *encoded % 1000;
        if quantity >= maximum { continue; }
        let moved = maximum.saturating_sub(quantity).min(remaining);
        *encoded = item * 1000 + quantity + moved;
        remaining -= moved;
        if remaining == 0 { return 1; }
    }
    for encoded in slots.iter_mut() {
        if *encoded != 0 { continue; }
        let moved = maximum.min(remaining);
        *encoded = item * 1000 + moved;
        remaining -= moved;
        if remaining == 0 { return 1; }
    }
    0
}


/// Move two inventory slots or merge compatible stacks. Durable tools never merge.
/// # Safety
/// Non-null `counts` and `durability` pointers must reference separate, correctly aligned, writable arrays of at least `slot_count` `u32` and `u16` values respectively for the duration of the call.
#[no_mangle]
pub unsafe extern "C" fn minefade_inventory_move_or_merge(
    counts: *mut u32,
    durability: *mut u16,
    slot_count: u32,
    source: u32,
    destination: u32,
    stack_limit: u16,
    source_durable: u8,
    destination_durable: u8,
) -> u8 {
    if counts.is_null() || durability.is_null() || source >= slot_count ||
        destination >= slot_count || source == destination {
        return 0;
    }
    let slots = unsafe { core::slice::from_raw_parts_mut(counts, slot_count as usize) };
    let wear = unsafe { core::slice::from_raw_parts_mut(durability, slot_count as usize) };
    let src = source as usize;
    let dst = destination as usize;
    let source_encoded = slots[src];
    let destination_encoded = slots[dst];
    let source_id = source_encoded / 1000;
    let source_amount = source_encoded % 1000;
    let destination_id = destination_encoded / 1000;
    let destination_amount = destination_encoded % 1000;

    if source_id == 0 || source_amount == 0 {
        if destination_id == 0 || destination_amount == 0 { return 0; }
        slots.swap(src, dst);
        wear.swap(src, dst);
        return 1;
    }
    if destination_id == source_id && destination_amount > 0 {
        let maximum = if stack_limit == 0 { 64u32 } else { (stack_limit as u32).min(999) };
        if source_durable != 0 || destination_durable != 0 || destination_amount >= maximum {
            return 0;
        }
        let moved = source_amount.min(maximum - destination_amount);
        if moved == 0 { return 0; }
        let remaining = source_amount - moved;
        slots[dst] = source_id * 1000 + destination_amount + moved;
        slots[src] = if remaining == 0 { 0 } else { source_id * 1000 + remaining };
        if remaining == 0 { wear[src] = 0; }
        return 1;
    }
    slots.swap(src, dst);
    wear.swap(src, dst);
    1
}

/// Split a stack into an empty destination slot, keeping all item counts exact.
/// # Safety
/// Non-null `counts` and `durability` pointers must reference separate, correctly aligned, writable arrays of at least `slot_count` `u32` and `u16` values respectively for the duration of the call.
#[no_mangle]
pub unsafe extern "C" fn minefade_inventory_split_stack(
    counts: *mut u32,
    durability: *mut u16,
    slot_count: u32,
    source: u32,
    destination: u32,
    stack_limit: u16,
    source_durable: u8,
) -> u8 {
    if counts.is_null() || durability.is_null() || source >= slot_count ||
        destination >= slot_count || source == destination || source_durable != 0 {
        return 0;
    }
    let slots = unsafe { core::slice::from_raw_parts_mut(counts, slot_count as usize) };
    let wear = unsafe { core::slice::from_raw_parts_mut(durability, slot_count as usize) };
    let src = source as usize;
    let dst = destination as usize;
    if slots[dst] != 0 { return 0; }
    let encoded = slots[src];
    let item_id = encoded / 1000;
    let amount = encoded % 1000;
    let maximum = if stack_limit == 0 { 64u32 } else { (stack_limit as u32).min(999) };
    if item_id == 0 || amount < 2 || maximum <= 1 { return 0; }
    let moved = amount / 2;
    if moved == 0 { return 0; }
    slots[src] = item_id * 1000 + (amount - moved);
    slots[dst] = item_id * 1000 + moved;
    wear[dst] = 0;
    1
}

/// # Safety
/// A non-null `counts` pointer must reference at least `slot_count` initialized, correctly aligned `u32` values that remain readable for the duration of the call.
#[no_mangle]
pub unsafe extern "C" fn minefade_inventory_selected_item_id(
    counts: *const u32,
    slot_count: u32,
    selected_slot: u32,
) -> u16 {
    if counts.is_null() || selected_slot >= slot_count { return 0; }
    let slots = unsafe { core::slice::from_raw_parts(counts, slot_count as usize) };
    let encoded = slots[selected_slot as usize];
    if encoded == 0 { 0 } else { (encoded / 1000).min(u16::MAX as u32) as u16 }
}

/// # Safety
/// A non-null `counts` pointer must reference at least `slot_count` correctly aligned, writable `u32` values for the duration of the call.
#[no_mangle]
pub unsafe extern "C" fn minefade_inventory_consume_selected(
    counts: *mut u32,
    slot_count: u32,
    selected_slot: u32,
    amount: u16,
) -> u8 {
    if counts.is_null() || selected_slot >= slot_count || amount == 0 { return 0; }
    let slots = unsafe { core::slice::from_raw_parts_mut(counts, slot_count as usize) };
    let encoded = slots[selected_slot as usize];
    if encoded == 0 { return 0; }
    let item = encoded / 1000;
    let quantity = encoded % 1000;
    if quantity < amount as u32 { return 0; }
    let remaining = quantity - amount as u32;
    slots[selected_slot as usize] = if remaining == 0 { 0 } else { item * 1000 + remaining };
    1
}

/// # Safety
/// A non-null `state` must point to an exclusively accessible, correctly aligned, initialized and writable `MfPlayerState` for the duration of the call.
#[no_mangle]
pub unsafe extern "C" fn minefade_player_set_movement(
    state: *mut MfPlayerState,
    x: f32,
    y: f32,
) {
    let Some(state) = (unsafe { state.as_mut() }) else { return };
    let (x, y) = normalize_movement(x, y);
    state.movement_x = x;
    state.movement_y = y;
}

/// # Safety
/// A non-null `state` must point to an exclusively accessible, correctly aligned, initialized and writable `MfPlayerState` for the duration of the call.
#[no_mangle]
pub unsafe extern "C" fn minefade_player_rotate(
    state: *mut MfPlayerState,
    delta_x: f32,
    delta_y: f32,
) {
    let Some(state) = (unsafe { state.as_mut() }) else { return };
    let dx = finite_or(delta_x, 0.0);
    let dy = finite_or(delta_y, 0.0);
    state.yaw = finite_or(state.yaw, -PI * 0.5) + dx * 0.0042;
    state.pitch = (finite_or(state.pitch, 0.0) - dy * 0.0042).clamp(-1.35, 1.35);
    state.yaw = (state.yaw + PI).rem_euclid(2.0 * PI) - PI;
}

/// # Safety
/// A non-null `state` must point to an exclusively accessible, correctly aligned, initialized and writable `MfPlayerState` for the duration of the call.
#[no_mangle]
pub unsafe extern "C" fn minefade_player_jump(state: *mut MfPlayerState) {
    let Some(state) = (unsafe { state.as_mut() }) else { return };
    if state.grounded != 0 {
        state.vertical_velocity = 7.2;
        state.grounded = 0;
    }
}

/// # Safety
/// A non-null `state` must point to an exclusively accessible, correctly aligned, initialized and writable `MfPlayerState` for the duration of the call.
#[no_mangle]
pub unsafe extern "C" fn minefade_player_swim_up(state: *mut MfPlayerState, fluid_kind: u8) {
    let Some(state) = (unsafe { state.as_mut() }) else { return };
    // 1 = water, 2 = lava. The bounded impulse is deliberately weaker in lava.
    let impulse = match fluid_kind { 1 => 3.8, 2 => 1.9, _ => return };
    // Preserve the previous max/min NaN handling (NaN becomes zero) while
    // using clamp for the finite and infinite cases.
    let swim_base = if state.vertical_velocity.is_nan() {
        0.0
    } else {
        state.vertical_velocity.clamp(0.0, 2.5)
    };
    state.vertical_velocity = swim_base + impulse;
    state.grounded = 0;
}


/// # Safety
/// A non-null `state` must point to an exclusively accessible, correctly aligned, initialized and writable `MfPlayerState`. Any supplied `is_solid` callback must be callable with the declared C ABI, and `user_data` must remain valid for each callback invocation.
#[no_mangle]
pub unsafe extern "C" fn minefade_player_update(
    state: *mut MfPlayerState,
    delta_seconds: f32,
    in_fluid: u8,
    is_solid: MfIsSolidCallback,
    user_data: *mut c_void,
) {
    let Some(state) = (unsafe { state.as_mut() }) else { return };

    state.x = finite_or(state.x, 8.0);
    state.y = finite_or(state.y, 13.0).clamp(1.0, 94.0);
    state.z = finite_or(state.z, 8.0);
    state.yaw = finite_or(state.yaw, -PI * 0.5);
    state.pitch = finite_or(state.pitch, 0.0).clamp(-1.35, 1.35);
    state.vertical_velocity = finite_or(state.vertical_velocity, 0.0);
    let (movement_x, movement_y) = normalize_movement(state.movement_x, state.movement_y);
    state.movement_x = movement_x;
    state.movement_y = movement_y;

    let dt = finite_or(delta_seconds, 0.0).clamp(0.0, 0.05);
    if dt <= 0.0 {
        return;
    }

    state.animation_time = (finite_or(state.animation_time, 0.0) + dt).rem_euclid(4096.0);

    // Fluid mode is explicit: 0=air, 1=water, 2=lava. Keep the C ABI byte
    // compatible while giving water and lava different movement resistance.
    let fluid_mode = in_fluid.min(2);
    let fluid = fluid_mode != 0;
    let speed = match fluid_mode { 1 => 2.85, 2 => 1.15, _ => 5.0 };
    let forward_x = state.yaw.cos();
    let forward_z = state.yaw.sin();
    let right_x = -forward_z;
    let right_z = forward_x;
    let move_x = (forward_x * movement_y + right_x * movement_x) * speed * dt;
    let move_z = (forward_z * movement_y + right_z * movement_x) * speed * dt;

    if move_x.abs() + move_z.abs() > 0.0001 {
        state.walk_phase += dt * if fluid { 5.0 } else { 8.5 };
        state.walk_phase = state.walk_phase.rem_euclid(2.0 * PI);
    }

    let horizontal_steps = ((move_x.abs().max(move_z.abs()) / 0.12).ceil() as i32).max(1);
    let step_x = move_x / horizontal_steps as f32;
    let step_z = move_z / horizontal_steps as f32;

    for _ in 0..horizontal_steps {
        let next_x = state.x + step_x;
        if !unsafe { collides_at(is_solid, user_data, next_x, state.y, state.z) } {
            state.x = next_x;
        }
        let next_z = state.z + step_z;
        if !unsafe { collides_at(is_solid, user_data, state.x, state.y, next_z) } {
            state.z = next_z;
        }
    }

    // Keep a grounded player resting on a supporting block. Without this
    // contact probe, gravity is applied on every frame, the player drops a
    // fraction of a centimetre, then gets snapped up by collision again.
    // The probe happens after horizontal movement so walking off an edge still
    // starts a real fall.
    if state.grounded != 0 && state.vertical_velocity <= 0.0
        && unsafe { collides_at(is_solid, user_data, state.x, state.y - 0.08, state.z) }
    {
        state.vertical_velocity = 0.0;
        return;
    }

    let (gravity, terminal_velocity, buoyancy) = match fluid_mode {
        1 => (3.2, -1.8, 4.4),
        2 => (2.0, -1.0, 2.6),
        _ => (22.0, -32.0, 0.0),
    };
    state.vertical_velocity = (state.vertical_velocity + (buoyancy - gravity) * dt)
        .max(terminal_velocity);
    let vertical_move = state.vertical_velocity * dt;
    let vertical_steps = ((vertical_move.abs() / 0.10).ceil() as i32).max(1);
    let vertical_step = vertical_move / vertical_steps as f32;
    state.grounded = 0;

    for _ in 0..vertical_steps {
        let next_y = state.y + vertical_step;
        if !unsafe { collides_at(is_solid, user_data, state.x, next_y, state.z) } {
            state.y = next_y;
            continue;
        }
        if vertical_step < 0.0 {
            let foot_block_y = floor_i32(next_y + 0.06);
            state.y = (foot_block_y + 1) as f32;
            state.vertical_velocity = 0.0;
            state.grounded = 1;
        } else {
            let head_block_y = floor_i32(next_y + BODY_HEIGHT - 0.06);
            state.y = head_block_y as f32 - BODY_HEIGHT + 0.06;
            state.vertical_velocity = 0.0;
        }
        break;
    }

    if state.y <= 0.0 {
        state.y = 1.0;
        state.vertical_velocity = 0.0;
        state.grounded = 1;
    }
    state.y = state.y.clamp(1.0, 94.0);
}

/// Applies a water/lava swim cycle to the already evaluated base player pose.
/// # Safety
/// A non-null `output` must point to one exclusively accessible, correctly aligned and writable `MfPlayerPose` for the duration of the call.
#[no_mangle]
pub unsafe extern "C" fn minefade_player_apply_fluid_pose(
    fluid_kind: u8, animation_phase: f32, output: *mut MfPlayerPose,
) {
    let Some(output) = (unsafe { output.as_mut() }) else { return };
    if fluid_kind == 0 { return; }
    let phase = finite_or(animation_phase, 0.0);
    let strength = if fluid_kind == 1 { 1.0 } else if fluid_kind == 2 { 0.55 } else { return };
    let swim = (phase * 3.6).sin() * strength;
    output.left_arm_pitch = -0.62 + swim * 0.34;
    output.right_arm_pitch = -0.62 - swim * 0.34;
    output.left_leg_pitch = swim * 0.42;
    output.right_leg_pitch = -swim * 0.42;
    output.torso_pitch = 0.12 * strength;
    output.torso_bob = (phase * 2.4).sin().abs() * 0.018 * strength;
}

/// # Safety
/// A non-null `state` must point to a correctly aligned, initialized and readable `MfPlayerState`; a non-null `output` must point to an exclusively accessible, correctly aligned and writable `MfPlayerPose`.
#[no_mangle]
pub unsafe extern "C" fn minefade_player_compute_pose(
    state: *const MfPlayerState,
    animation_quality: u8,
    animations_enabled: u8,
    output: *mut MfPlayerPose,
) {
    let Some(output) = (unsafe { output.as_mut() }) else { return };
    *output = MfPlayerPose::default();
    if animations_enabled == 0 {
        return;
    }
    let Some(state) = (unsafe { state.as_ref() }) else { return };

    let quality = quality_scale(animation_quality.min(2));
    let move_amount = (state.movement_x * state.movement_x
        + state.movement_y * state.movement_y).sqrt().clamp(0.0, 1.0);
    let walking = move_amount > 0.05;
    let gait = finite_or(state.walk_phase, 0.0);
    let idle = finite_or(state.animation_time, 0.0);
    let jump = (state.vertical_velocity.abs() / 7.2).clamp(0.0, 1.0);
    let swing = if walking {
        gait.sin() * 0.34 * move_amount * quality
    } else {
        (idle * 1.35).sin() * 0.035 * quality
    };
    let breath = (idle * 1.9).sin() * 0.018 * quality;
    let settle = if state.grounded == 0 { jump * 0.05 } else { 0.0 };

    let blink_cycle = idle.rem_euclid(5.1);
    let blink = if blink_cycle > 4.88 {
        ((blink_cycle - 4.88) / 0.22).sin().abs()
    } else if blink_cycle < 0.10 {
        (1.0 - blink_cycle / 0.10).max(0.0) * 0.6
    } else {
        0.0
    };

    *output = MfPlayerPose {
        left_arm_pitch: swing * 0.96 - settle,
        right_arm_pitch: -swing * 0.96 - settle,
        left_leg_pitch: -swing,
        right_leg_pitch: swing,
        torso_bob: if walking {
            (gait * 2.0).cos().abs() * 0.026 * quality
        } else {
            breath
        },
        torso_pitch: if walking {
            state.movement_y.clamp(-1.0, 1.0) * 0.065
        } else {
            breath * 0.45
        },
        head_yaw: (idle * 0.72).sin() * 0.035 * quality,
        head_pitch: (idle * 1.05).sin() * 0.022 * quality - settle,
        eyelid: blink.clamp(0.0, 1.0),
        jump_amount: jump,
    };
}

/// Evaluates third-person locomotion and action poses without changing the legacy pose ABI.
///
/// # Safety
/// The state and output pointers must be null or point to valid values for this call;
/// the actions pointer must be null or point to a readable MfPlayerActionState.
#[no_mangle]
pub unsafe extern "C" fn minefade_player_compute_pose_v2(
    state: *const MfPlayerState,
    actions: *const MfPlayerActionState,
    animation_quality: u8,
    animations_enabled: u8,
    fluid_kind: u8,
    animation_phase: f32,
    output: *mut MfPlayerPoseV2,
) {
    let Some(output) = (unsafe { output.as_mut() }) else { return };
    *output = MfPlayerPoseV2::default();
    let Some(state) = (unsafe { state.as_ref() }) else { return };
    let mut base = MfPlayerPose::default();
    unsafe {
        minefade_player_compute_pose(state, animation_quality, animations_enabled, &mut base);
        minefade_player_apply_fluid_pose(fluid_kind, animation_phase, &mut base);
    }
    output.base = base;
    if animations_enabled == 0 { return; }
    let Some(actions) = (unsafe { actions.as_ref() }) else { return };

    let amount = finite_or(actions.amount, 0.0).clamp(0.0, 1.0);
    let death = finite_or(actions.death_progress, 0.0).clamp(0.0, 1.0);
    let fall = finite_or(actions.fall_amount, 0.0).clamp(0.0, 1.0);
    let landing = finite_or(actions.landing_amount, 0.0).clamp(0.0, 1.0);
    let moving = (state.movement_x * state.movement_x + state.movement_y * state.movement_y)
        .sqrt().clamp(0.0, 1.0);
    let sprint = if actions.flags & 1 != 0 && moving > 0.05 { moving } else { 0.0 };
    let crouch = if actions.flags & 2 != 0 && state.grounded != 0 { 1.0 } else { 0.0 };
    output.sprint_amount = sprint;
    output.crouch_amount = crouch;

    if sprint > 0.0 {
        output.base.left_leg_pitch *= 1.32;
        output.base.right_leg_pitch *= 1.32;
        output.base.left_arm_pitch *= 1.18;
        output.base.right_arm_pitch *= 1.18;
        output.base.torso_pitch += 0.08 * sprint;
        output.base.torso_bob *= 1.24;
    }
    if crouch > 0.0 {
        output.base.left_leg_pitch *= 0.52;
        output.base.right_leg_pitch *= 0.52;
        output.base.torso_pitch += 0.22;
        output.base.torso_bob -= 0.025;
        output.foot_lift -= 0.035;
    }
    if state.grounded == 0 {
        output.base.left_arm_pitch -= 0.28 * fall;
        output.base.right_arm_pitch -= 0.28 * fall;
        output.base.left_leg_pitch += 0.16 * fall;
        output.base.right_leg_pitch += 0.16 * fall;
        output.foot_lift += 0.06 * fall;
        output.base.torso_pitch += 0.06 * fall;
    }
    if landing > 0.0 {
        let compression = landing * (1.0 - landing * 0.35);
        output.base.left_leg_pitch -= 0.35 * compression;
        output.base.right_leg_pitch -= 0.35 * compression;
        output.base.torso_pitch += 0.24 * compression;
        output.base.torso_bob -= 0.035 * compression;
        output.foot_lift -= 0.025 * compression;
    }

    match actions.kind {
        1 => {
            output.base.right_arm_pitch -= 1.18 * amount;
            output.base.torso_pitch -= 0.12 * amount;
            output.right_arm_roll += 0.14 * amount;
            output.weapon_pitch -= 0.72 * amount;
            let windup = ((amount - 0.26) / 0.24).clamp(0.0, 1.0);
            let recovery = ((0.88 - amount) / 0.30).clamp(0.0, 1.0);
            output.hit_window = (windup * recovery).clamp(0.0, 1.0);
        }
        2 => { output.base.right_arm_pitch -= 0.82 * amount; output.weapon_pitch -= 0.18 * amount; }
        3 => { output.base.right_arm_pitch -= 0.94 * amount; output.base.head_pitch -= 0.18 * amount; }
        4 => {
            output.torso_roll = 0.58 * amount;
            output.base.left_leg_pitch -= 0.18 * amount;
            output.base.right_leg_pitch += 0.18 * amount;
        }
        5 => {
            output.base.torso_pitch += 0.34 * amount;
            output.base.head_pitch += 0.22 * amount;
            output.base.left_arm_pitch -= 0.38 * amount;
            output.base.right_arm_pitch -= 0.38 * amount;
        }
        6 => {
            output.base.left_arm_pitch -= 0.88 * amount;
            output.base.right_arm_pitch -= 0.88 * amount;
            output.left_arm_roll -= 0.18 * amount;
            output.right_arm_roll += 0.18 * amount;
            output.base.torso_pitch += 0.08 * amount;
        }
        7 => {
            let sway = (finite_or(state.animation_time, 0.0) * 9.0).sin() * amount;
            output.torso_roll = sway * 0.22;
            output.base.head_yaw += sway * 0.12;
            output.base.left_arm_pitch -= 0.22 * amount;
            output.base.right_arm_pitch -= 0.22 * amount;
        }
        _ => {}
    }

    if death > 0.0 {
        output.base.torso_pitch += 0.48 * death;
        output.base.head_pitch += 0.62 * death;
        output.base.left_arm_pitch = -0.95 * death;
        output.base.right_arm_pitch = -0.95 * death;
        output.base.left_leg_pitch *= 1.0 - death;
        output.base.right_leg_pitch *= 1.0 - death;
        output.torso_roll *= 1.0 - death;
        output.hit_window = 0.0;
    }
    let quality = quality_scale(animation_quality.min(2));
    output.torso_roll *= quality;
    output.left_arm_roll *= quality;
    output.right_arm_roll *= quality;
    output.weapon_pitch *= quality;
    output.foot_lift = finite_or(output.foot_lift, 0.0).clamp(-0.12, 0.16);
}

/// # Safety
/// A non-null `state` must point to an exclusively accessible, correctly aligned, initialized and writable `MfEntityState`. Any supplied callbacks must be callable with their declared C ABI, and `user_data` must remain valid during callback invocations.
#[no_mangle]
pub unsafe extern "C" fn minefade_entity_update(
    state: *mut MfEntityState,
    delta_seconds: f32,
    is_solid: MfIsSolidCallback,
    surface_height: MfSurfaceHeightCallback,
    user_data: *mut c_void,
) {
    let Some(state) = (unsafe { state.as_mut() }) else { return };
    let dt = finite_or(delta_seconds, 0.0).clamp(0.0, 0.05);
    if dt <= 0.0 {
        return;
    }
    state.phase = (finite_or(state.phase, 0.0)
        + dt * finite_or(state.speed, 0.0).clamp(0.0, 3.0)).rem_euclid(4096.0);

    let target_x = state.x + state.phase.sin() * dt * 0.5;
    let target_z = state.z + (state.phase * 0.7).cos() * dt * 0.5;
    let y_cell = floor_i32(state.y - 0.05);
    if unsafe { cell_is_solid(is_solid, user_data, floor_i32(target_x), y_cell, floor_i32(target_z)) } {
        state.x = target_x;
        state.z = target_z;
    }
    if let Some(get_height) = surface_height {
        state.y = unsafe { get_height(floor_i32(state.x), floor_i32(state.z), user_data) } as f32 + 1.0;
    }
}

/// # Safety
/// A non-null `output` must point to one exclusively accessible, correctly aligned and writable `MfEntityPose` for the duration of the call.
#[no_mangle]
pub unsafe extern "C" fn minefade_entity_compute_pose(
    kind: i32,
    phase: f32,
    animation_time: f32,
    behavior: u8,
    animation_quality: u8,
    animations_enabled: u8,
    output: *mut MfEntityPose,
) {
    let Some(output) = (unsafe { output.as_mut() }) else { return };
    *output = MfEntityPose::default();
    if animations_enabled == 0 {
        return;
    }
    let quality = quality_scale(animation_quality.min(2));
    let phase = finite_or(phase, 0.0);
    let time = finite_or(animation_time, 0.0);
    let mut gait = (phase * 8.0).sin() * 0.24 * quality;
    let idle = (time * 1.2 + phase).sin();
    let blink_cycle = (time + phase * 0.12).rem_euclid(6.0);
    let eyelid = if blink_cycle > 5.72 {
        ((blink_cycle - 5.72) / 0.28 * PI).sin().abs()
    } else {
        0.0
    };
    if behavior == 2 {
        // Grazing/eating: feet remain planted while the head dips in short,
        // repeated bites with a gentle body settle.
        let bite = (time * 4.2 + phase * 0.31).sin().abs();
        *output = MfEntityPose {
            front_left_leg_pitch: 0.0,
            front_right_leg_pitch: 0.0,
            rear_left_leg_pitch: 0.0,
            rear_right_leg_pitch: 0.0,
            body_bob: (time * 2.4 + phase).sin() * 0.012 * quality,
            head_pitch: 0.28 + bite * 0.12,
            head_yaw: (time * 0.8 + phase).sin() * 0.025 * quality,
            tail_yaw: (time * 1.5 + phase).sin() * 0.08 * quality,
            left_wing_roll: 0.0,
            right_wing_roll: 0.0,
            eyelid: eyelid.clamp(0.0, 1.0),
        };
        return;
    }
    if behavior == 1 { gait *= 1.38; } // passive creature fleeing
    if behavior == 3 { gait *= 1.22; } // hostile creature pursuing
    if kind == 2 {
        let flap = (phase * 13.0).sin() * 0.72 * quality;
        *output = MfEntityPose {
            front_left_leg_pitch: (phase * 8.0).sin() * 0.08 * quality,
            front_right_leg_pitch: -(phase * 8.0).sin() * 0.08 * quality,
            rear_left_leg_pitch: 0.0,
            rear_right_leg_pitch: 0.0,
            body_bob: (phase * 13.0).sin().abs() * 0.035 * quality,
            head_pitch: idle * 0.045 * quality,
            head_yaw: (time * 0.62).sin() * 0.035 * quality,
            tail_yaw: (phase * 2.4).sin() * 0.12 * quality,
            left_wing_roll: flap,
            right_wing_roll: -flap,
            eyelid: eyelid.clamp(0.0, 1.0),
        };
    } else if kind == 4 || kind == 5 {
        // Humanoid NPCs use the front leg channels as arm pivots and the rear
        // channels as legs; both models share the same lightweight gait solver.
        let arm_swing = (phase * 8.0).sin() * 0.18 * quality;
        let raise = if kind == 4 { 0.12 } else { 0.035 };
        *output = MfEntityPose {
            front_left_leg_pitch: raise + arm_swing,
            front_right_leg_pitch: raise - arm_swing,
            rear_left_leg_pitch: -gait * 0.72,
            rear_right_leg_pitch: gait * 0.72,
            body_bob: (phase * 16.0).cos().abs() * 0.022 * quality,
            head_pitch: idle * 0.035 * quality,
            head_yaw: (time * 0.5 + phase).sin() * 0.045 * quality,
            tail_yaw: 0.0,
            left_wing_roll: 0.0,
            right_wing_roll: 0.0,
            eyelid: eyelid.clamp(0.0, 1.0),
        };
    } else if kind == 6 {
        // Rabbits use a smaller, springier hopping gait rather than a heavy walk.
        let hop = (phase * 6.0).sin();
        *output = MfEntityPose {
            front_left_leg_pitch: -hop * 0.18 * quality,
            front_right_leg_pitch: hop * 0.18 * quality,
            rear_left_leg_pitch: hop * 0.38 * quality,
            rear_right_leg_pitch: -hop * 0.38 * quality,
            body_bob: hop.abs() * 0.075 * quality,
            head_pitch: idle * 0.055 * quality,
            head_yaw: (time * 0.7).sin() * 0.035 * quality,
            tail_yaw: (phase * 3.0).sin() * 0.20 * quality,
            left_wing_roll: 0.0,
            right_wing_roll: 0.0,
            eyelid: eyelid.clamp(0.0, 1.0),
        };
    } else {
        *output = MfEntityPose {
            front_left_leg_pitch: gait,
            front_right_leg_pitch: -gait,
            rear_left_leg_pitch: -gait,
            rear_right_leg_pitch: gait,
            body_bob: (phase * 16.0).cos().abs() * 0.018 * quality,
            head_pitch: idle * 0.05 * quality,
            head_yaw: (time * 0.48 + phase).sin() * 0.018 * quality,
            tail_yaw: (phase * 2.1).sin() * 0.16 * quality,
            left_wing_roll: 0.0,
            right_wing_roll: 0.0,
            eyelid: eyelid.clamp(0.0, 1.0),
        };
    }
}

/// # Safety
/// A non-null `state` must point to an exclusively accessible, correctly aligned, initialized and writable `MfDroppedItemState`. Any supplied `is_solid` callback must be callable with its declared C ABI, and `user_data` must remain valid during callback invocations.
#[no_mangle]
pub unsafe extern "C" fn minefade_dropped_item_update(
    state: *mut MfDroppedItemState,
    delta_seconds: f32,
    is_solid: MfIsSolidCallback,
    user_data: *mut c_void,
) {
    let Some(state) = (unsafe { state.as_mut() }) else { return };
    let dt = finite_or(delta_seconds, 0.0).clamp(0.0, 0.05);
    if dt <= 0.0 { return; }
    state.age = (finite_or(state.age, 0.0) + dt).max(0.0);
    state.x = finite_or(state.x, 0.0);
    state.y = finite_or(state.y, 0.0);
    state.z = finite_or(state.z, 0.0);
    state.velocity_x = finite_or(state.velocity_x, 0.0);
    state.velocity_y = (finite_or(state.velocity_y, 0.0) - 17.5 * dt).max(-20.0);
    state.velocity_z = finite_or(state.velocity_z, 0.0);

    let next_x = state.x + state.velocity_x * dt;
    if unsafe { cell_is_solid(is_solid, user_data, floor_i32(next_x), floor_i32(state.y - 0.10), floor_i32(state.z)) } {
        state.velocity_x *= -0.22;
    } else {
        state.x = next_x;
    }

    let next_z = state.z + state.velocity_z * dt;
    if unsafe { cell_is_solid(is_solid, user_data, floor_i32(state.x), floor_i32(state.y - 0.10), floor_i32(next_z)) } {
        state.velocity_z *= -0.22;
    } else {
        state.z = next_z;
    }

    let next_y = state.y + state.velocity_y * dt;
    let feet_block_y = floor_i32(next_y - 0.12);
    if state.velocity_y <= 0.0
        && unsafe { cell_is_solid(is_solid, user_data, floor_i32(state.x), feet_block_y, floor_i32(state.z)) }
    {
        state.y = (feet_block_y + 1) as f32 + 0.12;
        state.velocity_y *= -0.20;
        if state.velocity_y.abs() < 0.55 { state.velocity_y = 0.0; }
        state.velocity_x *= 0.78;
        state.velocity_z *= 0.78;
    } else {
        let head_block_y = floor_i32(next_y + 0.12);
        if state.velocity_y > 0.0
            && unsafe { cell_is_solid(is_solid, user_data, floor_i32(state.x), head_block_y, floor_i32(state.z)) }
        {
            state.velocity_y = 0.0;
        } else {
            state.y = next_y;
        }
    }
}

/// # Safety
/// A non-null `state` must point to one exclusively accessible, correctly aligned, initialized and writable `MfEnvironmentState` for the duration of the call.
#[no_mangle]
pub unsafe extern "C" fn minefade_environment_update(
    state: *mut MfEnvironmentState,
    delta_seconds: f32,
) {
    let Some(state) = (unsafe { state.as_mut() }) else { return };
    let dt = finite_or(delta_seconds, 0.0).clamp(0.0, 0.1);
    state.time_of_day = (finite_or(state.time_of_day, 0.25) + dt / 720.0).rem_euclid(1.0);
    let sun = (state.time_of_day * 2.0 * PI - PI * 0.5).sin();
    state.daylight = (0.17 + (sun + 1.0) * 0.415).clamp(0.17, 1.0);
}

/// # Safety
/// A non-null `state` must point to an initialized, correctly aligned `MfEnvironmentState`; a non-null `output_rgb` must reference three correctly aligned, writable `f32` values.
#[no_mangle]
pub unsafe extern "C" fn minefade_environment_sky_color(
    state: *const MfEnvironmentState,
    output_rgb: *mut f32,
) {
    if output_rgb.is_null() {
        return;
    }
    let daylight = match unsafe { state.as_ref() } {
        Some(value) => finite_or(value.daylight, 1.0).clamp(0.17, 1.0),
        None => 1.0,
    };
    let night = 1.0 - daylight;
    unsafe {
        *output_rgb.add(0) = 0.42 - night * 0.30;
        *output_rgb.add(1) = 0.68 - night * 0.48;
        *output_rgb.add(2) = 0.88 - night * 0.30;
    }
}

/// # Safety
/// A non-null `state` must point to an initialized, correctly aligned `MfEnvironmentState`; a non-null `output_xyz` must reference three correctly aligned, writable `f32` values.
#[no_mangle]
pub unsafe extern "C" fn minefade_environment_sun_direction(
    state: *const MfEnvironmentState,
    output_xyz: *mut f32,
) {
    if output_xyz.is_null() {
        return;
    }
    let time = match unsafe { state.as_ref() } {
        Some(value) => finite_or(value.time_of_day, 0.25),
        None => 0.25,
    };
    let angle = time * 2.0 * PI;
    unsafe {
        *output_xyz.add(0) = -angle.cos();
        *output_xyz.add(1) = -angle.sin().max(0.12);
        *output_xyz.add(2) = -0.35;
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    extern "C" fn flat_ground(_x: i32, y: i32, _z: i32, _user: *mut c_void) -> u8 {
        if y <= 1 { 1 } else { 0 }
    }

    extern "C" fn flat_surface(_x: i32, _z: i32, _user: *mut c_void) -> i32 {
        0
    }

    #[test]
    fn dropped_item_physics_advances_age_and_bounces_on_ground() {
        let mut item = MfDroppedItemState {
            x: 0.5, y: 1.25, z: 0.5,
            velocity_x: 0.0, velocity_y: -1.0, velocity_z: 0.0,
            age: 0.0,
        };
        unsafe { minefade_dropped_item_update(&mut item, 0.05, Some(flat_ground), core::ptr::null_mut()) };
        assert!(item.age > 0.0);
        assert!(item.y >= 1.12);
        assert!(item.velocity_y >= 0.0);
        assert!(item.x.is_finite() && item.z.is_finite());
    }

    #[test]
    fn inventory_merges_stacks_and_fills_empty_slots() {
        let mut slots = [2008u32, 0, 0, 0, 0, 0, 0, 0, 0];
        assert_eq!(unsafe { minefade_inventory_can_add(slots.as_ptr(), 9, 2, 60, 64) }, 1);
        assert_eq!(unsafe { minefade_inventory_add(slots.as_mut_ptr(), 9, 2, 60, 64) }, 1);
        assert_eq!(slots[0], 2064);
        assert_eq!(slots[1], 2004);
        assert_eq!(unsafe { minefade_inventory_selected_item_id(slots.as_ptr(), 9, 1) }, 2);
        assert_eq!(unsafe { minefade_inventory_consume_selected(slots.as_mut_ptr(), 9, 1, 4) }, 1);
        assert_eq!(slots[1], 0);
    }

    #[test]
    fn inventory_rejects_overflow_atomically_and_observes_stack_limit() {
        let mut slots = [2064u32, 2064, 3064, 0, 0, 0, 0, 0, 0];
        let before = slots;
        assert_eq!(unsafe { minefade_inventory_can_add(slots.as_ptr(), 3, 2, 1, 64) }, 0);
        assert_eq!(unsafe { minefade_inventory_add(slots.as_mut_ptr(), 3, 2, 1, 64) }, 0);
        assert_eq!(slots, before);
        let mut restricted = [0u32; 9];
        assert_eq!(unsafe { minefade_inventory_add(restricted.as_mut_ptr(), 9, 69, 25, 16) }, 1);
        assert_eq!(restricted[0], 69016);
        assert_eq!(restricted[1], 69009);
        assert_eq!(unsafe { minefade_inventory_consume_selected(restricted.as_mut_ptr(), 9, 0, 17) }, 0);
        assert_eq!(restricted[0], 69016);
    }

    #[test]
    fn inventory_move_merge_split_and_durability_are_transactional() {
        let mut slots = [2008u32, 2060, 0, 0];
        let mut wear = [0u16; 4];
        assert_eq!(unsafe {
            minefade_inventory_move_or_merge(slots.as_mut_ptr(), wear.as_mut_ptr(), 4, 0, 1, 64, 0, 0)
        }, 1);
        assert_eq!(slots[0], 2004);
        assert_eq!(slots[1], 2064);
        assert_eq!(unsafe {
            minefade_inventory_split_stack(slots.as_mut_ptr(), wear.as_mut_ptr(), 4, 1, 2, 64, 0)
        }, 1);
        assert_eq!(slots[1], 2032);
        assert_eq!(slots[2], 2032);

        slots[0] = 3001;
        slots[1] = 3002;
        wear[0] = 17;
        wear[1] = 9;
        assert_eq!(unsafe {
            minefade_inventory_move_or_merge(slots.as_mut_ptr(), wear.as_mut_ptr(), 4, 0, 1, 1, 1, 1)
        }, 0);
        assert_eq!(slots[0], 3001);
        assert_eq!(wear[0], 17);
        assert_eq!(unsafe {
            minefade_inventory_move_or_merge(slots.as_mut_ptr(), wear.as_mut_ptr(), 4, 0, 3, 1, 1, 0)
        }, 1);
        assert_eq!(slots[3], 3001);
        assert_eq!(wear[3], 17);
        assert_eq!(unsafe {
            minefade_inventory_split_stack(slots.as_mut_ptr(), wear.as_mut_ptr(), 4, 3, 0, 64, 1)
        }, 0);
    }

    #[test]
    fn fluid_pose_animates_limbs_and_remains_finite() {
        let mut pose = MfPlayerPose::default();
        unsafe { minefade_player_apply_fluid_pose(1, 1.2, &mut pose) };
        assert!(pose.left_arm_pitch < 0.0 && pose.right_arm_pitch < 0.0);
        assert_ne!(pose.left_arm_pitch, pose.right_arm_pitch);
        assert!(pose.left_leg_pitch.is_finite() && pose.right_leg_pitch.is_finite());
        let water_pose = pose;
        unsafe { minefade_player_apply_fluid_pose(2, 1.2, &mut pose) };
        assert!(pose.torso_pitch < water_pose.torso_pitch);
    }

    #[test]
    fn swimming_adds_a_bounded_upward_impulse_for_water_and_lava() {
        let mut water = MfPlayerState::default();
        unsafe { minefade_player_swim_up(&mut water, 1) };
        assert!((3.7..=3.9).contains(&water.vertical_velocity));
        assert_eq!(water.grounded, 0);
        let mut lava = MfPlayerState::default();
        unsafe { minefade_player_swim_up(&mut lava, 2) };
        assert!((1.8..=2.0).contains(&lava.vertical_velocity));
        let before = water.vertical_velocity;
        unsafe { minefade_player_swim_up(&mut water, 9) };
        assert_eq!(water.vertical_velocity, before);
    }

    #[test]
    fn water_and_lava_apply_distinct_drag_and_buoyancy() {
        let mut water = MfPlayerState { x: 4.0, y: 3.0, z: 4.0, movement_y: 1.0, ..Default::default() };
        let mut lava = water;
        unsafe {
            minefade_player_update(&mut water, 0.05, 1, Some(flat_ground), core::ptr::null_mut());
            minefade_player_update(&mut lava, 0.05, 2, Some(flat_ground), core::ptr::null_mut());
        }
        assert!(water.z.is_finite() && lava.z.is_finite());
        assert!(water.vertical_velocity > lava.vertical_velocity);
        assert!(water.x - 4.0 > lava.x - 4.0);
    }

    #[test]
    fn combat_damage_uses_bounded_armour_mitigation() {
        assert!((minefade_combat_mitigate_damage(10.0, 0, 0) - 10.0).abs() < 0.0001);
        assert!((minefade_combat_mitigate_damage(10.0, 0, 4) - 6.8).abs() < 0.0001);
        assert!((minefade_combat_mitigate_damage(10.0, 20, 4) - 2.5).abs() < 0.0001);
        assert_eq!(minefade_combat_mitigate_damage(f32::NAN, 20, 4), 0.0);
        assert_eq!(minefade_combat_mitigate_damage(-4.0, 0, 0), 0.0);
    }

    #[test]
    fn movement_is_normalized_and_rotation_is_bounded() {
        let mut state = MfPlayerState { x: 0.0, y: 1.0, z: 0.0, grounded: 1, ..Default::default() };
        unsafe { minefade_player_set_movement(&mut state, 3.0, 4.0) };
        assert!((state.movement_x * state.movement_x + state.movement_y * state.movement_y - 1.0).abs() < 0.0001);
        unsafe { minefade_player_rotate(&mut state, 10000.0, 10000.0) };
        assert!((-PI..=PI).contains(&state.yaw));
        assert!((-1.35..=1.35).contains(&state.pitch));
    }

    #[test]
    fn jump_and_gravity_preserve_ground_and_vertical_limits() {
        let mut state = MfPlayerState { x: 0.5, y: 2.0, z: 0.5, grounded: 1, ..Default::default() };
        unsafe { minefade_player_jump(&mut state) };
        assert_eq!(state.grounded, 0);
        assert!(state.vertical_velocity > 7.0);
        for _ in 0..180 {
            unsafe { minefade_player_update(&mut state, 1.0 / 60.0, 0, Some(flat_ground), core::ptr::null_mut()) };
        }
        assert!(state.y >= 1.0);
        assert!(state.grounded != 0);
        assert_eq!(state.vertical_velocity, 0.0);
    }

    #[test]
    fn animations_are_finite_and_disable_cleanly() {
        let state = MfPlayerState { movement_y: 1.0, walk_phase: 1.2, animation_time: 2.0, grounded: 1, ..Default::default() };
        let mut pose = MfPlayerPose::default();
        unsafe { minefade_player_compute_pose(&state, 2, 1, &mut pose) };
        assert!(pose.left_arm_pitch.is_finite());
        assert!(pose.torso_bob.abs() > 0.0);
        unsafe { minefade_player_compute_pose(&state, 2, 0, &mut pose) };
        assert_eq!(pose, MfPlayerPose::default());
    }

    #[test]
    fn player_pose_v2_animates_sprint_combat_guard_and_death() {
        let state = MfPlayerState {
            movement_y: 1.0, walk_phase: 1.2, animation_time: 2.0,
            vertical_velocity: -4.0, grounded: 0, ..Default::default()
        };
        let mut actions = MfPlayerActionState {
            kind: 1, flags: 1, amount: 0.6, fall_amount: 0.55, ..Default::default()
        };
        let mut pose = MfPlayerPoseV2::default();
        unsafe { minefade_player_compute_pose_v2(&state, &actions, 2, 1, 0, 1.2, &mut pose) };
        assert!(pose.base.right_arm_pitch < 0.0);
        assert!(pose.sprint_amount > 0.0);
        assert!((0.0..=1.0).contains(&pose.hit_window));
        assert!(pose.weapon_pitch.is_finite() && pose.torso_roll.is_finite());
        actions.kind = 6;
        unsafe { minefade_player_compute_pose_v2(&state, &actions, 2, 1, 0, 1.2, &mut pose) };
        assert!(pose.left_arm_roll < 0.0 && pose.right_arm_roll > 0.0);
        actions.kind = 0;
        actions.death_progress = 0.75;
        unsafe { minefade_player_compute_pose_v2(&state, &actions, 2, 1, 0, 1.2, &mut pose) };
        assert!(pose.base.torso_pitch > 0.0);
        assert_eq!(pose.hit_window, 0.0);
        unsafe { minefade_player_compute_pose_v2(&state, &actions, 2, 0, 0, 0.0, &mut pose) };
        assert_eq!(pose, MfPlayerPoseV2::default());
    }

    #[test]
    fn player_pose_v2_crouch_and_landing_are_bounded() {
        let grounded = MfPlayerState { movement_y: 0.4, grounded: 1, ..Default::default() };
        let actions = MfPlayerActionState { flags: 2, landing_amount: 0.8, ..Default::default() };
        let mut pose = MfPlayerPoseV2::default();
        unsafe { minefade_player_compute_pose_v2(&grounded, &actions, 2, 1, 0, 0.0, &mut pose) };
        assert_eq!(pose.crouch_amount, 1.0);
        assert!(pose.base.torso_pitch > 0.0);
        assert!(pose.foot_lift.is_finite());
        let airborne = MfPlayerState { vertical_velocity: -8.0, grounded: 0, ..Default::default() };
        let falling = MfPlayerActionState { fall_amount: 1.0, ..Default::default() };
        unsafe { minefade_player_compute_pose_v2(&airborne, &falling, 2, 1, 0, 0.0, &mut pose) };
        assert!(pose.foot_lift > 0.0);
    }


    #[test]
    fn eating_pose_holds_legs_and_animates_head_bites() {
        let mut pose = MfEntityPose::default();
        unsafe { minefade_entity_compute_pose(0, 2.4, 3.1, 2, 2, 1, &mut pose) };
        assert_eq!(pose.front_left_leg_pitch, 0.0);
        assert_eq!(pose.front_right_leg_pitch, 0.0);
        assert_eq!(pose.rear_left_leg_pitch, 0.0);
        assert_eq!(pose.rear_right_leg_pitch, 0.0);
        assert!(pose.head_pitch > 0.28);
    }

    #[test]
    fn fleeing_and_pursuing_poses_keep_finite_motion() {
        let mut flee = MfEntityPose::default();
        let mut pursuit = MfEntityPose::default();
        unsafe { minefade_entity_compute_pose(0, 1.1, 2.0, 1, 2, 1, &mut flee) };
        unsafe { minefade_entity_compute_pose(4, 1.1, 2.0, 3, 2, 1, &mut pursuit) };
        assert!(flee.front_left_leg_pitch.is_finite());
        assert!(pursuit.front_right_leg_pitch.is_finite());
        assert!(flee.body_bob.is_finite() && pursuit.body_bob.is_finite());
    }

    #[test]
    fn entities_and_environment_remain_deterministic() {
        let mut entity = MfEntityState { x: 2.0, y: 1.0, z: 2.0, phase: 0.0, speed: 0.5, kind: 2 };
        unsafe { minefade_entity_update(&mut entity, 0.016, Some(flat_ground), Some(flat_surface), core::ptr::null_mut()) };
        assert!(entity.x.is_finite() && entity.y.is_finite() && entity.z.is_finite());
        let mut pose = MfEntityPose::default();
        unsafe { minefade_entity_compute_pose(2, entity.phase, 1.0, 0, 2, 1, &mut pose) };
        assert!(pose.left_wing_roll.abs() > 0.0);
        for kind in 0..=6 {
            unsafe { minefade_entity_compute_pose(kind, 1.2, 1.8, 0, 2, 1, &mut pose) };
            assert!(pose.front_left_leg_pitch.is_finite());
            assert!(pose.front_right_leg_pitch.is_finite());
            assert!(pose.rear_left_leg_pitch.is_finite());
            assert!(pose.rear_right_leg_pitch.is_finite());
            assert!(pose.body_bob.is_finite());
            assert!(pose.head_yaw.is_finite());
            assert!(pose.eyelid.is_finite());
        }
        let mut env = MfEnvironmentState { time_of_day: 0.25, daylight: 1.0 };
        unsafe { minefade_environment_update(&mut env, 60.0) };
        assert!(env.time_of_day > 0.25 && env.daylight.is_finite());
    }
}
