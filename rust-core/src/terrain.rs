//! Deterministic, batched terrain sampling for Minefade.
//!
//! The v1 formulas intentionally mirror the previous VoxelWorld.cpp generator.
//! Keeping these values stable prevents seams when an old save generates new
//! chunks after an update. New terrain styles must use a versioned generator.
use core::slice;

pub const CHUNK_SIZE: usize = 16;
pub const WORLD_HEIGHT: usize = 96;
pub const COLUMN_COUNT: usize = CHUNK_SIZE * CHUNK_SIZE;
pub const NOISE_COUNT: usize = COLUMN_COUNT * WORLD_HEIGHT;

#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct MfTerrainColumn {
    pub biome: u8,
    pub reserved: [u8; 3],
    pub height: i32,
    pub temperature: f32,
    pub humidity: f32,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct MfTerrainNoiseColumn {
    pub cave_a: [f32; WORLD_HEIGHT],
    pub cave_b: [f32; WORLD_HEIGHT],
    pub cavern: [f32; WORLD_HEIGHT],
    pub ore: [f32; WORLD_HEIGHT],
    pub cave_climate: f32,
}

impl Default for MfTerrainNoiseColumn {
    fn default() -> Self {
        Self {
            cave_a: [0.0; WORLD_HEIGHT],
            cave_b: [0.0; WORLD_HEIGHT],
            cavern: [0.0; WORLD_HEIGHT],
            ore: [0.0; WORLD_HEIGHT],
            cave_climate: 0.0,
        }
    }
}

#[inline]
fn hash(mut value: u32) -> u32 {
    value ^= value >> 16;
    value = value.wrapping_mul(0x7feb_352d);
    value ^= value >> 15;
    value = value.wrapping_mul(0x846c_a68b);
    value ^ (value >> 16)
}

#[inline]
fn lerp(a: f32, b: f32, t: f32) -> f32 {
    a + (b - a) * t
}

#[inline]
fn noise2d(seed: u32, x: f32, z: f32) -> f32 {
    if !x.is_finite() || !z.is_finite() {
        return 0.0;
    }
    let ix = x.floor() as i32;
    let iz = z.floor() as i32;
    let fx = x - ix as f32;
    let fz = z - iz as f32;
    #[inline]
    fn gradient(seed: u32, px: i32, pz: i32, dx: f32, dz: f32) -> f32 {
        let mut h = seed;
        h ^= (px as u32).wrapping_mul(0x9e37_79b9);
        h ^= (pz as u32).wrapping_mul(0x85eb_ca6b);
        const DIRECTIONS: [[f32; 2]; 8] = [
            [1.0, 0.0], [-1.0, 0.0], [0.0, 1.0], [0.0, -1.0],
            [0.7071067, 0.7071067], [-0.7071067, 0.7071067],
            [0.7071067, -0.7071067], [-0.7071067, -0.7071067],
        ];
        let g = DIRECTIONS[(hash(h) & 7) as usize];
        g[0] * dx + g[1] * dz
    }
    let u = fx * fx * fx * (fx * (fx * 6.0 - 15.0) + 10.0);
    let v = fz * fz * fz * (fz * (fz * 6.0 - 15.0) + 10.0);
    let n00 = gradient(seed, ix, iz, fx, fz);
    let n10 = gradient(seed, ix + 1, iz, fx - 1.0, fz);
    let n01 = gradient(seed, ix, iz + 1, fx, fz - 1.0);
    let n11 = gradient(seed, ix + 1, iz + 1, fx - 1.0, fz - 1.0);
    (lerp(lerp(n00, n10, u), lerp(n01, n11, u), v) * 1.4142135).clamp(-1.0, 1.0)
}

#[inline]
fn fractal_noise2d(
    seed: u32, x: f32, z: f32, octaves: i32, persistence: f32, lacunarity: f32,
) -> f32 {
    let mut amplitude = 1.0f32;
    let mut frequency = 1.0f32;
    let mut total = 0.0f32;
    let mut normalizer = 0.0f32;
    let count = octaves.clamp(1, 6);
    for _ in 0..count {
        total += noise2d(seed, x * frequency, z * frequency) * amplitude;
        normalizer += amplitude;
        amplitude *= persistence.clamp(0.2, 0.85);
        frequency *= lacunarity.clamp(1.5, 3.0);
    }
    if normalizer > 0.0 { (total / normalizer).clamp(-1.0, 1.0) } else { 0.0 }
}

// Stable numeric IDs matching VoxelWorld::Biome. Do not reorder.
const PLAINS: u8 = 0;
const FOREST: u8 = 1;
const DESERT: u8 = 2;
const SNOW: u8 = 3;
const OCEAN: u8 = 4;
const MOUNTAINS: u8 = 5;
const SWAMP: u8 = 6;
const SAVANNA: u8 = 7;
const RIVER: u8 = 8;
const BEACH: u8 = 9;
const TAIGA: u8 = 10;
const BIRCH_FOREST: u8 = 11;
const DARK_FOREST: u8 = 12;
const JUNGLE: u8 = 13;
const CHERRY_GROVE: u8 = 14;
const BADLANDS: u8 = 15;
const MUSHROOM_FIELDS: u8 = 16;
const ICE_SPIKES: u8 = 17;
const MANGROVE_SWAMP: u8 = 18;
const STONY_PEAKS: u8 = 19;

fn sample_column(seed: u32, x: i32, z: i32, flat: bool) -> MfTerrainColumn {
    if flat {
        return MfTerrainColumn { biome: PLAINS, reserved: [0; 3], height: 3, temperature: 0.0, humidity: 0.0 };
    }
    let fx = x as f32;
    let fz = z as f32;
    let temperature = fractal_noise2d(seed, fx * 0.0028 + 217.0, fz * 0.0028 - 71.0, 3, 0.52, 2.0);
    let humidity = fractal_noise2d(seed, fx * 0.0042 - 493.0, fz * 0.0042 + 119.0, 3, 0.54, 2.0);
    let continental = fractal_noise2d(seed, fx * 0.0019 + 901.0, fz * 0.0019 + 401.0, 4, 0.56, 2.0);
    let mountain_field = fractal_noise2d(seed, fx * 0.009 - 83.0, fz * 0.009 + 29.0, 3, 0.50, 2.1);
    let river_warp = noise2d(seed, fx * 0.0022 + 173.0, fz * 0.0022 - 311.0) * 0.75;
    let river_field = noise2d(
        seed,
        fx * 0.0105 + river_warp * 2.0 + 57.0,
        fz * 0.0105 - river_warp * 2.0 - 93.0,
    );

    let biome = if continental < -0.50 { OCEAN }
    else if continental > -0.30 && continental < 0.43 && river_field.abs() < 0.026 { RIVER }
    else if continental > -0.55 && continental < -0.39 && river_field.abs() > 0.045 { BEACH }
    else if temperature < -0.52 && mountain_field > 0.12 { ICE_SPIKES }
    else if temperature > 0.38 && humidity < -0.14 { BADLANDS }
    else if temperature > 0.27 && humidity > 0.42 && continental < 0.24 { JUNGLE }
    else if temperature > 0.16 && humidity > 0.47 && continental < 0.10 { MANGROVE_SWAMP }
    else if humidity > 0.48 && temperature > -0.12 && continental < 0.24 { SWAMP }
    else if temperature < -0.15 && humidity > 0.08 { TAIGA }
    else if temperature > 0.02 && temperature < 0.38 && humidity > 0.17 && humidity < 0.44 && mountain_field > 0.02 { CHERRY_GROVE }
    else if continental > 0.38 && mountain_field > 0.24 && temperature > 0.10 { STONY_PEAKS }
    else if continental > 0.38 && mountain_field > -0.10 { MOUNTAINS }
    else if temperature > 0.34 && humidity < -0.04 { DESERT }
    else if temperature < -0.36 { SNOW }
    else if humidity > 0.53 { DARK_FOREST }
    else if humidity > 0.22 { BIRCH_FOREST }
    else if temperature > 0.20 && humidity < 0.12 { SAVANNA }
    else if humidity > 0.08 { FOREST }
    else if temperature > -0.05 && humidity < -0.20 && continental > -0.18 { MUSHROOM_FIELDS }
    else { PLAINS };

    let erosion = fractal_noise2d(seed, fx * 0.0075 + 31.0, fz * 0.0075 - 17.0, 3, 0.48, 2.1);
    let peak_noise = fractal_noise2d(seed, fx * 0.017 - 83.0, fz * 0.017 + 29.0, 3, 0.56, 2.05);
    let detail = fractal_noise2d(seed, fx * 0.061 + 151.0, fz * 0.061 - 97.0, 2, 0.36, 2.0);
    let ridged = 1.0 - peak_noise.abs();
    let continental_mask = ((continental + 0.18) * 1.65).clamp(0.0, 1.0);
    let mountain_mask = ((continental - 0.13) * 2.25).clamp(0.0, 1.0);
    let mut height = 44.0 + continental * 16.0 + erosion * 8.5
        + continental_mask * 4.0 + mountain_mask * (ridged * 34.0 - 5.0)
        + detail * 2.6;

    if biome == DESERT || biome == SAVANNA || biome == BADLANDS { height += 1.5; }
    if biome == SNOW { height += 3.0; }
    if biome == ICE_SPIKES { height += 11.0 + peak_noise.max(0.0) * 13.0; }
    if biome == STONY_PEAKS { height += 8.0 + ridged * 7.0; }
    if biome == BADLANDS { height = 48.0 + continental * 5.0 + erosion.abs() * 4.0 + detail * 1.3; }
    if biome == MUSHROOM_FIELDS { height = 42.0 + erosion * 2.2 + detail * 1.1; }
    if biome == SWAMP || biome == MANGROVE_SWAMP { height = 33.4 + erosion * 1.9 + detail * 0.7; }
    if biome == BEACH { height = 29.0 + erosion * 1.0 + detail * 0.45; }
    if biome == RIVER { height = 30.2 + erosion * 1.1 + detail * 0.45; }
    if biome == OCEAN { height = 22.5 + continental * 4.5 + erosion * 1.8; }

    MfTerrainColumn {
        biome,
        reserved: [0; 3],
        height: (height.round() as i32).clamp(5, WORLD_HEIGHT as i32 - 7),
        temperature,
        humidity,
    }
}

#[no_mangle]
pub unsafe extern "C" fn minefade_terrain_sample_column(
    seed: u32, x: i32, z: i32, flat_world: u8, output: *mut MfTerrainColumn,
) -> u8 {
    let Some(output) = (unsafe { output.as_mut() }) else { return 0 };
    *output = sample_column(seed, x, z, flat_world != 0);
    1
}

#[no_mangle]
pub unsafe extern "C" fn minefade_terrain_generate_chunk(
    seed: u32,
    chunk_x: i32,
    chunk_z: i32,
    flat_world: u8,
    columns: *mut MfTerrainColumn,
    column_capacity: u32,
    noise_columns: *mut MfTerrainNoiseColumn,
    noise_capacity: u32,
) -> u8 {
    if columns.is_null() || column_capacity < COLUMN_COUNT as u32 {
        return 0;
    }
    if flat_world == 0 && (noise_columns.is_null() || noise_capacity < COLUMN_COUNT as u32) {
        return 0;
    }
    let Some(base_x) = chunk_x.checked_mul(CHUNK_SIZE as i32) else { return 0 };
    let Some(base_z) = chunk_z.checked_mul(CHUNK_SIZE as i32) else { return 0 };
    let output = unsafe { slice::from_raw_parts_mut(columns, COLUMN_COUNT) };

    if flat_world != 0 {
        for z in 0..CHUNK_SIZE {
            for x in 0..CHUNK_SIZE {
                let Some(world_x) = base_x.checked_add(x as i32) else { return 0 };
                let Some(world_z) = base_z.checked_add(z as i32) else { return 0 };
                output[z * CHUNK_SIZE + x] = sample_column(seed, world_x, world_z, true);
            }
        }
        return 1;
    }

    let noise_output = unsafe { slice::from_raw_parts_mut(noise_columns, COLUMN_COUNT) };
    for z in 0..CHUNK_SIZE {
        for x in 0..CHUNK_SIZE {
            let index = z * CHUNK_SIZE + x;
            let Some(world_x) = base_x.checked_add(x as i32) else { return 0 };
            let Some(world_z) = base_z.checked_add(z as i32) else { return 0 };
            let column = sample_column(seed, world_x, world_z, false);
            output[index] = column;
            let noise = &mut noise_output[index];
            noise.cave_climate = noise2d(seed, world_x as f32 * 0.013 + 49.0, world_z as f32 * 0.013 - 83.0);
            // C++ only consumes cave/ore samples up to the surface height.
            // Avoid calculating unused noise for the empty sky above each column.
            for y in 0..=column.height as usize {
                let fy = y as f32;
                noise.cave_a[y] = noise2d(seed, world_x as f32 * 0.086 + fy * 0.029, world_z as f32 * 0.086 - fy * 0.033);
                noise.cave_b[y] = noise2d(seed, world_x as f32 * 0.047 - fy * 0.018 + 45.0, world_z as f32 * 0.047 + fy * 0.023 - 12.0);
                noise.cavern[y] = noise2d(seed, world_x as f32 * 0.031 + fy * 0.014 + 81.0, world_z as f32 * 0.031 - fy * 0.016 - 46.0);
                noise.ore[y] = noise2d(seed, world_x as f32 * 0.29 + fy * 0.13, world_z as f32 * 0.29 - fy * 0.17);
            }
        }
    }
    1
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn terrain_sampling_is_seeded_stable_and_bounded() {
        let a = sample_column(0x4d464445, -123, 456, false);
        let b = sample_column(0x4d464445, -123, 456, false);
        assert_eq!(a, b);
        assert!((5..=(WORLD_HEIGHT as i32 - 7)).contains(&a.height));
        assert!(a.biome <= STONY_PEAKS);
        assert!(a.temperature.is_finite() && a.humidity.is_finite());
        assert_ne!(a, sample_column(0x12345678, -123, 456, false));
    }

    #[test]
    fn flat_world_keeps_the_legacy_four_block_profile_height() {
        let sample = sample_column(42, -500, 900, true);
        assert_eq!(sample.biome, PLAINS);
        assert_eq!(sample.height, 3);
        assert_eq!(sample.temperature, 0.0);
        assert_eq!(sample.humidity, 0.0);
    }

    #[test]
    fn chunk_batch_matches_single_column_at_negative_and_positive_edges() {
        let mut columns = [MfTerrainColumn::default(); COLUMN_COUNT];
        let mut noise = vec![MfTerrainNoiseColumn::default(); COLUMN_COUNT];
        assert_eq!(unsafe {
            minefade_terrain_generate_chunk(
                0x4d464445, -1, 2, 0,
                columns.as_mut_ptr(), COLUMN_COUNT as u32,
                noise.as_mut_ptr(), COLUMN_COUNT as u32,
            )
        }, 1);
        let edge = sample_column(0x4d464445, -1, 32, false);
        assert_eq!(columns[15], edge);
        assert!(noise[15].cave_a[0].is_finite());
        assert!(noise[15].ore[WORLD_HEIGHT - 1].is_finite());
    }

    #[test]
    fn chunk_noise_is_deterministic_and_neighbor_coordinates_are_continuous() {
        let mut first_columns = [MfTerrainColumn::default(); COLUMN_COUNT];
        let mut first_noise = vec![MfTerrainNoiseColumn::default(); COLUMN_COUNT];
        let mut second_columns = [MfTerrainColumn::default(); COLUMN_COUNT];
        let mut second_noise = vec![MfTerrainNoiseColumn::default(); COLUMN_COUNT];
        for (cols, noise, cx) in [
            (&mut first_columns, &mut first_noise, -1),
            (&mut second_columns, &mut second_noise, -1),
        ] {
            assert_eq!(unsafe {
                minefade_terrain_generate_chunk(
                    77, cx, 0, 0, cols.as_mut_ptr(), COLUMN_COUNT as u32,
                    noise.as_mut_ptr(), COLUMN_COUNT as u32,
                )
            }, 1);
        }
        assert_eq!(first_columns, second_columns);
        assert_eq!(first_noise[0].cave_a, second_noise[0].cave_a);
        let left_edge = sample_column(77, -1, 0, false);
        assert_eq!(first_columns[15], left_edge);
    }

    #[test]
    fn invalid_batch_buffers_fail_without_writing() {
        let mut columns = [MfTerrainColumn::default(); COLUMN_COUNT];
        assert_eq!(unsafe {
            minefade_terrain_generate_chunk(
                1, 0, 0, 0, columns.as_mut_ptr(), 1,
                core::ptr::null_mut(), 0,
            )
        }, 0);
        assert_eq!(unsafe {
            minefade_terrain_sample_column(1, 0, 0, 0, core::ptr::null_mut())
        }, 0);
    }
}
