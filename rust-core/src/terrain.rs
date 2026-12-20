//! Deterministic, batched terrain sampling for Minefade.
//!
//! The v1 formulas intentionally mirror the previous VoxelWorld.cpp generator.
//! Keeping these values stable prevents seams when an old save generates new
//! chunks after an update. New terrain styles must use a versioned generator.
use core::slice;

pub const CHUNK_SIZE: usize = 16;
pub const WORLD_HEIGHT: usize = 96;
pub const COLUMN_COUNT: usize = CHUNK_SIZE * CHUNK_SIZE;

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


#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct MfTerrainStructureDefinition {
    pub structure_hash: u32,
    pub chance: f32,
    pub first_block: u32,
    pub block_count: u32,
    pub replace_existing: u8,
    pub reserved: [u8; 3],
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct MfTerrainStructureBlock {
    pub x: i16,
    pub y: i16,
    pub z: i16,
    pub block_id: u16,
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
// These rounded constants are part of the historical terrain-noise algorithm.
 // Preserve them to avoid changing generated terrain for a given seed.
#[allow(clippy::approx_constant)]
fn noise2d(seed: u32, x: f32, z: f32) -> f32 {
    if !x.is_finite() || !z.is_finite() {
        return 0.0;
    }
    let ix = x.floor() as i32;
    let iz = z.floor() as i32;
    let fx = x - ix as f32;
    let fz = z - iz as f32;
    // Keep the legacy normalized diagonal coefficient so terrain sampling
    // remains deterministic for existing generation algorithms.
    #[allow(clippy::approx_constant)]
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
const SAVANNA_PLATEAU: u8 = 20;
const WINDSWEPT_SAVANNA: u8 = 21;
const OLD_GROWTH_PINE_TAIGA: u8 = 22;
const SNOWY_TAIGA: u8 = 23;
const SNOWY_PLAINS: u8 = 24;
const WARM_OCEAN: u8 = 25;
const LUKEWARM_OCEAN: u8 = 26;
const COLD_OCEAN: u8 = 27;
const DEEP_OCEAN: u8 = 28;
const DEEP_COLD_OCEAN: u8 = 29;
const DEEP_FROZEN_OCEAN: u8 = 30;
const DESERT_LAKES: u8 = 31;
 // Appended biome IDs preserve all legacy values 0..31.
const REDWOOD_FOREST: u8 = 32;
const AUTUMN_FOREST: u8 = 33;
const ALPINE_GROVE: u8 = 34;
// These IDs are appended after 342 source blocks and 97 synthetic items.
const REDWOOD_LOG: u16 = 439;
const REDWOOD_LEAVES: u16 = 442;
const AUTUMN_LOG: u16 = 454;
const AUTUMN_LEAVES: u16 = 457;
const ALPINE_LOG: u16 = 469;
const ALPINE_LEAVES: u16 = 472;
const REDWOOD_GRASS: u16 = 484;
const AUTUMN_GRASS: u16 = 485;
const ALPINE_GRASS: u16 = 486;

// Kept in test builds as the historical single-column oracle used by
// determinism and compatibility tests. Production generation uses batched
// generation-version dispatch below.
#[cfg(test)]
fn sample_column(seed: u32, x: i32, z: i32, flat: bool) -> MfTerrainColumn {
    sample_column_v1(seed, x, z, flat)
}

fn sample_column_v1(seed: u32, x: i32, z: i32, flat: bool) -> MfTerrainColumn {
    if flat {
        return MfTerrainColumn { biome: PLAINS, reserved: [0; 3], height: 3, temperature: 0.0, humidity: 0.0 };
    }
    let fx = x as f32;
    let fz = z as f32;
    let climate_warp = noise2d(seed, fx * 0.00135 + 731.0, fz * 0.00135 - 419.0) * 0.12;
    let temperature = fractal_noise2d(seed, fx * 0.0028 + 217.0 + climate_warp, fz * 0.0028 - 71.0, 4, 0.52, 2.0);
    let humidity = fractal_noise2d(seed, fx * 0.0042 - 493.0 + climate_warp * 0.6, fz * 0.0042 + 119.0 - climate_warp, 4, 0.54, 2.0);
    let continental_base = fractal_noise2d(seed, fx * 0.0019 + 901.0, fz * 0.0019 + 401.0, 4, 0.56, 2.0);
    let continental_detail = fractal_noise2d(seed, fx * 0.0031 - 607.0, fz * 0.0031 + 283.0, 3, 0.48, 2.0);
    let continental = (continental_base * 0.88 + continental_detail * 0.12).clamp(-1.0, 1.0);
    let mountain_field = fractal_noise2d(seed, fx * 0.009 - 83.0, fz * 0.009 + 29.0, 3, 0.50, 2.1);
    let river_warp = noise2d(seed, fx * 0.0022 + 173.0, fz * 0.0022 - 311.0) * 0.75;
    let river_field = noise2d(
        seed,
        fx * 0.0105 + river_warp * 2.0 + 57.0,
        fz * 0.0105 - river_warp * 2.0 - 93.0,
    );

    let biome = if continental < -0.68 {
        if temperature > 0.50 { WARM_OCEAN }
        else if temperature > 0.15 { LUKEWARM_OCEAN }
        else if temperature < -0.48 { DEEP_FROZEN_OCEAN }
        else if temperature < -0.15 { DEEP_COLD_OCEAN }
        else { DEEP_OCEAN }
    } else if continental < -0.50 {
        if temperature > 0.50 { WARM_OCEAN }
        else if temperature > 0.15 { LUKEWARM_OCEAN }
        else if temperature < -0.30 { COLD_OCEAN }
        else { OCEAN }
    } else if continental > -0.30 && continental < 0.43 && river_field.abs() < 0.026 { RIVER }
    else if continental > -0.55 && continental < -0.39 && river_field.abs() > 0.045 { BEACH }
    else if temperature < -0.52 && mountain_field > 0.12 { ICE_SPIKES }
    else if temperature > 0.40 && humidity < -0.16 && continental > 0.20 { DESERT_LAKES }
    else if temperature > 0.38 && humidity < -0.14 { BADLANDS }
    else if temperature > 0.27 && humidity > 0.42 && continental < 0.24 { JUNGLE }
    else if temperature > 0.16 && humidity > 0.47 && continental < 0.10 { MANGROVE_SWAMP }
    else if humidity > 0.48 && temperature > -0.12 && continental < 0.24 { SWAMP }
    else if temperature < -0.38 && humidity > 0.28 { SNOWY_TAIGA }
    else if temperature < -0.46 { SNOWY_PLAINS }
    else if temperature < -0.15 && humidity > 0.42 && continental > 0.12 { OLD_GROWTH_PINE_TAIGA }
    else if temperature < -0.15 && humidity > 0.08 { TAIGA }
    else if temperature > 0.20 && humidity < 0.12 && mountain_field > 0.48 { WINDSWEPT_SAVANNA }
    else if temperature > 0.28 && humidity < 0.12 && mountain_field > 0.20 { SAVANNA_PLATEAU }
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

    let erosion = fractal_noise2d(seed, fx * 0.0071 + 31.0, fz * 0.0071 - 17.0, 4, 0.48, 2.15);
    let peak_noise = fractal_noise2d(seed, fx * 0.019 - 83.0, fz * 0.019 + 29.0, 4, 0.56, 2.05);
    let detail = fractal_noise2d(seed, fx * 0.073 + 151.0, fz * 0.073 - 97.0, 3, 0.36, 2.0);
    let broad_shape = fractal_noise2d(seed, fx * 0.0037 + 349.0, fz * 0.0037 - 227.0, 3, 0.54, 2.0);
    let ridge_detail = fractal_noise2d(seed, fx * 0.027 + 97.0, fz * 0.027 - 191.0, 3, 0.50, 2.1);
    let ridged = (1.0 - peak_noise.abs()) * (0.78 + (1.0 - ridge_detail.abs()) * 0.22);
    let continental_mask = ((continental + 0.20) * 1.60).clamp(0.0, 1.0);
    let mountain_mask = ((continental - 0.10) * 2.35).clamp(0.0, 1.0);
    let plateau_mask = ((continental - 0.22) * 1.75).clamp(0.0, 1.0);
    let valley_mask = ((0.18 - continental).max(0.0) * 1.8).clamp(0.0, 1.0);
    let mut height = 43.0 + continental * 16.5 + erosion * 7.2
        + continental_mask * (3.0 + broad_shape * 2.2)
        + mountain_mask * (ridged * 38.0 - 6.0)
        + plateau_mask * (broad_shape.max(0.0) * 3.0)
        - valley_mask * (broad_shape.abs() * 1.8)
        + detail * 2.1;

    if biome == DESERT || biome == SAVANNA || biome == SAVANNA_PLATEAU
        || biome == WINDSWEPT_SAVANNA || biome == BADLANDS { height += 1.5; }
    if biome == SNOW || biome == SNOWY_PLAINS || biome == SNOWY_TAIGA { height += 3.0; }
    if biome == ICE_SPIKES { height += 12.0 + peak_noise.max(0.0) * 15.0; }
    if biome == STONY_PEAKS { height += 9.0 + ridged * 9.0; }
    if biome == MOUNTAINS { height += mountain_mask * (4.0 + ridge_detail.abs() * 3.0); }
    if biome == SAVANNA_PLATEAU { height += 7.0 + mountain_field.max(0.0) * 5.0; }
    if biome == WINDSWEPT_SAVANNA { height += 8.0 + ridged * 10.0; }
    if biome == OLD_GROWTH_PINE_TAIGA { height += 2.0 + ridged * 2.0; }
    if biome == SNOWY_PLAINS { height = 42.0 + erosion * 3.0 + detail * 1.0; }
    if biome == SNOWY_TAIGA { height += 1.5 + detail.abs() * 1.5; }
    if biome == DESERT_LAKES { height = 31.0 + erosion * 1.2 + detail * 0.5; }
    if biome == BADLANDS { height = 48.0 + continental * 5.0 + erosion.abs() * 4.0 + detail * 1.3; }
    if biome == MUSHROOM_FIELDS { height = 42.0 + erosion * 2.2 + detail * 1.1; }
    if biome == SWAMP || biome == MANGROVE_SWAMP { height = 33.4 + erosion * 1.9 + detail * 0.7; }
    if biome == BEACH { height = 29.0 + erosion * 1.0 + detail * 0.45; }
    if biome == RIVER { height = 30.2 + erosion * 1.1 + detail * 0.45; }
    if biome == OCEAN || biome == WARM_OCEAN || biome == LUKEWARM_OCEAN
        || biome == COLD_OCEAN || biome == DEEP_OCEAN
        || biome == DEEP_COLD_OCEAN || biome == DEEP_FROZEN_OCEAN {
        let depth_bias = if biome == DEEP_OCEAN || biome == DEEP_COLD_OCEAN
            || biome == DEEP_FROZEN_OCEAN { -5.0 } else { 0.0 };
        height = 22.5 + continental * 4.5 + erosion * 1.8 + depth_bias;
    }

    MfTerrainColumn {
        biome,
        reserved: [0; 3],
        height: (height.round() as i32).clamp(5, WORLD_HEIGHT as i32 - 7),
        temperature,
        humidity,
    }
}

/// Version 2 uses warped continental fields and a separate erosion/ridge signal.
/// The sampler remains coordinate-based: adjacent chunks share exact border columns.
fn sample_column_v2(seed: u32, x: i32, z: i32, flat: bool) -> MfTerrainColumn {
    if flat {
        return MfTerrainColumn { biome: PLAINS, reserved: [0; 3], height: 3, temperature: 0.0, humidity: 0.0 };
    }
    let fx = x as f32;
    let fz = z as f32;
    let warp_x = noise2d(seed ^ 0xA511_E9B3, fx * 0.0011 + 173.0, fz * 0.0011 - 311.0) * 82.0;
    let warp_z = noise2d(seed ^ 0x63D8_3595, fx * 0.0011 - 419.0, fz * 0.0011 + 227.0) * 82.0;
    let sx = fx + warp_x;
    let sz = fz + warp_z;

    let temperature = fractal_noise2d(seed ^ 0x9E37_79B9, sx * 0.0024 + 217.0, sz * 0.0024 - 71.0, 5, 0.52, 2.0);
    let humidity = fractal_noise2d(seed ^ 0x85EB_CA6B, sx * 0.0033 - 493.0, sz * 0.0033 + 119.0, 5, 0.54, 2.0);
    let continent_a = fractal_noise2d(seed ^ 0xC2B2_AE35, sx * 0.00145 + 901.0, sz * 0.00145 + 401.0, 5, 0.56, 2.0);
    let continent_b = fractal_noise2d(seed ^ 0x27D4_EB2F, sx * 0.0034 - 607.0, sz * 0.0034 + 283.0, 3, 0.48, 2.1);
    let continental = (continent_a * 0.82 + continent_b * 0.18).clamp(-1.0, 1.0);
    let erosion = fractal_noise2d(seed ^ 0x1656_67B1, sx * 0.0052 + 31.0, sz * 0.0052 - 17.0, 4, 0.48, 2.05);
    let mountain = fractal_noise2d(seed ^ 0xD3A2_646C, sx * 0.0105 - 83.0, sz * 0.0105 + 29.0, 4, 0.52, 2.0);
    let ridge_detail = fractal_noise2d(seed ^ 0xFD70_46C5, sx * 0.026 + 97.0, sz * 0.026 - 191.0, 3, 0.50, 2.05);
    let fine_detail = fractal_noise2d(seed ^ 0xB55A_4F09, sx * 0.067 + 151.0, sz * 0.067 - 97.0, 3, 0.36, 2.0);
    let river_warp = noise2d(seed ^ 0x94D0_49BB, sx * 0.0020 + 173.0, sz * 0.0020 - 311.0) * 0.65;
    let river_field = noise2d(seed ^ 0x369D_AA0F, sx * 0.0090 + river_warp * 1.8 + 57.0,
                              sz * 0.0090 - river_warp * 1.8 - 93.0);

    let biome = if continental < -0.69 {
        if temperature > 0.50 { WARM_OCEAN }
        else if temperature > 0.15 { LUKEWARM_OCEAN }
        else if temperature < -0.48 { DEEP_FROZEN_OCEAN }
        else if temperature < -0.15 { DEEP_COLD_OCEAN }
        else { DEEP_OCEAN }
    } else if continental < -0.50 {
        if temperature > 0.50 { WARM_OCEAN }
        else if temperature > 0.15 { LUKEWARM_OCEAN }
        else if temperature < -0.30 { COLD_OCEAN }
        else { OCEAN }
    } else if continental > -0.30 && continental < 0.43 && river_field.abs() < 0.022 { RIVER }
    else if continental > -0.55 && continental < -0.39 && river_field.abs() > 0.045 { BEACH }
    else if temperature < -0.52 && mountain > 0.10 { ICE_SPIKES }
    else if temperature > 0.40 && humidity < -0.16 && continental > 0.20 { DESERT_LAKES }
    else if temperature > 0.38 && humidity < -0.14 { BADLANDS }
    else if temperature > 0.27 && humidity > 0.42 && continental < 0.24 { JUNGLE }
    else if temperature > 0.16 && humidity > 0.47 && continental < 0.10 { MANGROVE_SWAMP }
    else if humidity > 0.48 && temperature > -0.12 && continental < 0.24 { SWAMP }
    else if temperature < -0.38 && humidity > 0.28 { SNOWY_TAIGA }
    else if temperature < -0.46 { SNOWY_PLAINS }
    else if temperature < -0.15 && humidity > 0.42 && continental > 0.12 { OLD_GROWTH_PINE_TAIGA }
    else if temperature < -0.15 && humidity > 0.08 { TAIGA }
    else if temperature > 0.20 && humidity < 0.12 && mountain > 0.48 { WINDSWEPT_SAVANNA }
    else if temperature > 0.28 && humidity < 0.12 && mountain > 0.20 { SAVANNA_PLATEAU }
    else if temperature > 0.02 && temperature < 0.38 && humidity > 0.17 && humidity < 0.44 && mountain > 0.02 { CHERRY_GROVE }
    else if continental > 0.38 && mountain > 0.24 && temperature > 0.10 { STONY_PEAKS }
    else if continental > 0.38 && mountain > -0.10 { MOUNTAINS }
    else if temperature > 0.34 && humidity < -0.04 { DESERT }
    else if temperature < -0.36 { SNOW }
    else if humidity > 0.53 { DARK_FOREST }
    else if humidity > 0.22 { BIRCH_FOREST }
    else if temperature > 0.20 && humidity < 0.12 { SAVANNA }
    else if humidity > 0.08 { FOREST }
    else if temperature > -0.05 && humidity < -0.20 && continental > -0.18 { MUSHROOM_FIELDS }
    else { PLAINS };

    let ridged = (1.0 - mountain.abs()).clamp(0.0, 1.0)
        * (0.76 + (1.0 - ridge_detail.abs()).clamp(0.0, 1.0) * 0.24);
    let continental_mask = ((continental + 0.18) * 1.55).clamp(0.0, 1.0);
    let mountain_mask = ((continental - 0.06) * 2.15).clamp(0.0, 1.0);
    let plateau_mask = ((continental - 0.20) * 1.7).clamp(0.0, 1.0);
    let valley_mask = ((0.20 - continental).max(0.0) * 1.7).clamp(0.0, 1.0);
    let mut height = 42.0 + continental * 16.0 + erosion * 5.8
        + continental_mask * (4.2 + continent_b * 2.0)
        + mountain_mask * (ridged * 34.0 - 4.0)
        + plateau_mask * (continent_b.max(0.0) * 3.2)
        - valley_mask * (continent_b.abs() * 1.5)
        + fine_detail * 1.7;

    if biome == DESERT || biome == SAVANNA || biome == SAVANNA_PLATEAU
        || biome == WINDSWEPT_SAVANNA || biome == BADLANDS { height += 1.2; }
    if biome == SNOW || biome == SNOWY_PLAINS || biome == SNOWY_TAIGA { height += 2.5; }
    if biome == ICE_SPIKES { height += 11.0 + mountain.max(0.0) * 14.0; }
    if biome == STONY_PEAKS { height += 8.0 + ridged * 8.0; }
    if biome == MOUNTAINS { height += mountain_mask * (4.0 + ridge_detail.abs() * 3.0); }
    if biome == SAVANNA_PLATEAU { height += 6.0 + mountain.max(0.0) * 4.0; }
    if biome == WINDSWEPT_SAVANNA { height += 7.0 + ridged * 9.0; }
    if biome == OLD_GROWTH_PINE_TAIGA { height += 1.8 + ridged * 1.8; }
    if biome == SNOWY_PLAINS { height = 42.0 + erosion * 2.7 + fine_detail * 0.8; }
    if biome == SNOWY_TAIGA { height += 1.2 + fine_detail.abs() * 1.3; }
    if biome == DESERT_LAKES { height = 31.0 + erosion * 1.0 + fine_detail * 0.45; }
    if biome == BADLANDS { height = 47.0 + continental * 5.0 + erosion.abs() * 3.6 + fine_detail * 1.0; }
    if biome == MUSHROOM_FIELDS { height = 42.0 + erosion * 2.0 + fine_detail * 0.9; }
    if biome == SWAMP || biome == MANGROVE_SWAMP { height = 33.4 + erosion * 1.6 + fine_detail * 0.55; }
    if biome == BEACH { height = 29.0 + erosion * 0.9 + fine_detail * 0.4; }
    if biome == RIVER { height = 30.2 + erosion * 0.9 + fine_detail * 0.4; }
    if matches!(biome, OCEAN | WARM_OCEAN | LUKEWARM_OCEAN | COLD_OCEAN
        | DEEP_OCEAN | DEEP_COLD_OCEAN | DEEP_FROZEN_OCEAN) {
        let depth_bias = if matches!(biome, DEEP_OCEAN | DEEP_COLD_OCEAN | DEEP_FROZEN_OCEAN) { -5.5 } else { 0.0 };
        height = 22.0 + continental * 4.2 + erosion * 1.5 + depth_bias;
    }

    MfTerrainColumn {
        biome,
        reserved: [0; 3],
        height: (height.round() as i32).clamp(5, WORLD_HEIGHT as i32 - 7),
        temperature,
        humidity,
    }
}

/// V3 adds three climate-selected forest sub-biomes without changing V1/V2.
fn sample_column_v3(seed: u32, x: i32, z: i32, flat: bool) -> MfTerrainColumn {
    let mut column = sample_column_v2(seed, x, z, flat);
    if flat { return column; }
    let original = column.biome;
    let forest = matches!(original, FOREST | BIRCH_FOREST | DARK_FOREST);
    let alpine_candidate = matches!(original, MOUNTAINS | STONY_PEAKS | TAIGA);
    if forest && column.temperature < -0.05 && column.humidity > 0.35 {
        column.biome = REDWOOD_FOREST;
        column.height = (column.height + 2).clamp(5, WORLD_HEIGHT as i32 - 7);
    } else if forest && column.temperature > 0.05 && column.temperature < 0.42
        && column.humidity > 0.10 && column.humidity < 0.46 {
        column.biome = AUTUMN_FOREST;
        column.height = (column.height + 1).clamp(5, WORLD_HEIGHT as i32 - 7);
    } else if alpine_candidate && column.temperature < 0.0 && column.humidity > -0.15 {
        column.biome = ALPINE_GROVE;
        column.height = (column.height + 3).clamp(5, WORLD_HEIGHT as i32 - 7);
    }
    column
}

fn sample_column_for_version(seed: u32, x: i32, z: i32, flat: bool, generation_version: u32) -> MfTerrainColumn {
    if generation_version >= 6 { sample_column_v3(seed, x, z, flat) }
    else if generation_version >= 5 { sample_column_v2(seed, x, z, flat) }
    else { sample_column_v1(seed, x, z, flat) }
}

#[no_mangle]
pub unsafe extern "C" fn minefade_terrain_sample_column(
    seed: u32, x: i32, z: i32, generation_version: u32,
    flat_world: u8, output: *mut MfTerrainColumn,
) -> u8 {
    let Some(output) = (unsafe { output.as_mut() }) else { return 0 };
    *output = sample_column_for_version(seed, x, z, flat_world != 0, generation_version);
    1
}

#[no_mangle]
pub unsafe extern "C" fn minefade_terrain_generate_chunk(
    seed: u32,
    chunk_x: i32,
    chunk_z: i32,
    generation_version: u32,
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
                output[z * CHUNK_SIZE + x] = sample_column_for_version(seed, world_x, world_z, true, generation_version);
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
            let column = sample_column_for_version(seed, world_x, world_z, false, generation_version);
            output[index] = column;
            let noise = &mut noise_output[index];
            if generation_version >= 5 {
                let warp = noise2d(seed ^ 0xA511_E9B3,
                    world_x as f32 * 0.018 + 173.0, world_z as f32 * 0.018 - 311.0) * 2.6;
                noise.cave_climate = noise2d(seed ^ 0x63D8_3595,
                    world_x as f32 * 0.011 + 49.0 + warp, world_z as f32 * 0.011 - 83.0 - warp);
                for y in 0..=column.height as usize {
                    let fy = y as f32;
                    noise.cave_a[y] = fractal_noise2d(seed ^ 0x9E37_79B9,
                        world_x as f32 * 0.051 + fy * 0.021 + warp,
                        world_z as f32 * 0.051 - fy * 0.019 - warp * 0.7, 3, 0.52, 2.0);
                    noise.cave_b[y] = fractal_noise2d(seed ^ 0x85EB_CA6B,
                        world_x as f32 * 0.039 - fy * 0.016 + 45.0 - warp * 0.4,
                        world_z as f32 * 0.039 + fy * 0.022 - 12.0 + warp, 3, 0.50, 2.0);
                    noise.cavern[y] = fractal_noise2d(seed ^ 0xC2B2_AE35,
                        world_x as f32 * 0.025 + fy * 0.012 + 81.0 + warp * 0.5,
                        world_z as f32 * 0.025 - fy * 0.014 - 46.0 - warp, 3, 0.54, 2.0);
                    noise.ore[y] = fractal_noise2d(seed ^ 0x27D4_EB2F,
                        world_x as f32 * 0.24 + fy * 0.13,
                        world_z as f32 * 0.24 - fy * 0.17, 2, 0.45, 2.0);
                }
            } else {
                noise.cave_climate = noise2d(seed, world_x as f32 * 0.013 + 49.0, world_z as f32 * 0.013 - 83.0);
                // Preserve the exact version-1 field for every existing world.
                for y in 0..=column.height as usize {
                    let fy = y as f32;
                    noise.cave_a[y] = noise2d(seed, world_x as f32 * 0.086 + fy * 0.029, world_z as f32 * 0.086 - fy * 0.033);
                    noise.cave_b[y] = noise2d(seed, world_x as f32 * 0.047 - fy * 0.018 + 45.0, world_z as f32 * 0.047 + fy * 0.023 - 12.0);
                    noise.cavern[y] = noise2d(seed, world_x as f32 * 0.031 + fy * 0.014 + 81.0, world_z as f32 * 0.031 - fy * 0.016 - 46.0);
                    noise.ore[y] = noise2d(seed, world_x as f32 * 0.29 + fy * 0.13, world_z as f32 * 0.29 - fy * 0.17);
                }
            }
        }
    }
    1
}


/// Build the block volume from stable terrain samples.
/// This stage owns strata, biome surface rules, cave carving, ore placement,
/// and the water table. Trees, vegetation and structures remain separate stages.
const BLOCK_COUNT: usize = CHUNK_SIZE * WORLD_HEIGHT * CHUNK_SIZE;
const SEA_LEVEL: i32 = 34;

#[inline]
fn voxel_index(x: usize, y: usize, z: usize) -> usize {
    (y * CHUNK_SIZE + z) * CHUNK_SIZE + x
}

#[no_mangle]
pub unsafe extern "C" fn minefade_terrain_build_chunk(
    seed: u32,
    chunk_x: i32,
    chunk_z: i32,
    generation_version: u32,
    columns: *const MfTerrainColumn,
    column_capacity: u32,
    noise_columns: *const MfTerrainNoiseColumn,
    noise_capacity: u32,
    custom_surface_blocks: *const u16,
    custom_filler_blocks: *const u16,
    custom_capacity: u32,
    output_blocks: *mut u16,
    output_capacity: u32,
) -> u8 {
    if columns.is_null() || column_capacity < COLUMN_COUNT as u32
        || noise_columns.is_null() || noise_capacity < COLUMN_COUNT as u32
        || custom_surface_blocks.is_null() || custom_filler_blocks.is_null()
        || custom_capacity < COLUMN_COUNT as u32
        || output_blocks.is_null() || output_capacity < BLOCK_COUNT as u32 {
        return 0;
    }
    let Some(base_x) = chunk_x.checked_mul(CHUNK_SIZE as i32) else { return 0 };
    let Some(base_z) = chunk_z.checked_mul(CHUNK_SIZE as i32) else { return 0 };

    let columns = unsafe { slice::from_raw_parts(columns, COLUMN_COUNT) };
    let noise_columns = unsafe { slice::from_raw_parts(noise_columns, COLUMN_COUNT) };
    let custom_surface = unsafe { slice::from_raw_parts(custom_surface_blocks, COLUMN_COUNT) };
    let custom_filler = unsafe { slice::from_raw_parts(custom_filler_blocks, COLUMN_COUNT) };
    let output = unsafe { slice::from_raw_parts_mut(output_blocks, BLOCK_COUNT) };
    output.fill(0);

    for z in 0..CHUNK_SIZE {
        for x in 0..CHUNK_SIZE {
            let column_index = z * CHUNK_SIZE + x;
            let column = columns[column_index];
            let noise = &noise_columns[column_index];
            let Some(world_x) = base_x.checked_add(x as i32) else { return 0 };
            let Some(world_z) = base_z.checked_add(z as i32) else { return 0 };
            let height = column.height.clamp(0, WORLD_HEIGHT as i32 - 1);
            let biome = column.biome;
            let mut y = 0i32;

            while y <= height {
                let mut block: u16 = if y < 17 { 285 } else { 1 }; // deepslate / stone
                if y == height {
                    block = match biome {
                        DESERT | OCEAN | BEACH | WARM_OCEAN | LUKEWARM_OCEAN
                            | COLD_OCEAN | DEEP_OCEAN | DEEP_COLD_OCEAN
                            | DEEP_FROZEN_OCEAN | DESERT_LAKES => 12,
                        REDWOOD_FOREST => REDWOOD_GRASS,
                        AUTUMN_FOREST => AUTUMN_GRASS,
                        ALPINE_GROVE if height > 62 && column.temperature < -0.25 => 98,
                        ALPINE_GROVE => ALPINE_GRASS,
                        RIVER => 13,
                        BADLANDS => 210,
                        MUSHROOM_FIELDS => 137,
                        MANGROVE_SWAMP => 321,
                        ICE_SPIKES => 212,
                        SNOW | SNOWY_PLAINS | SNOWY_TAIGA => 98,
                        MOUNTAINS if height > 69 => 98,
                        STONY_PEAKS if height > 63 => 1,
                        _ => 2,
                    };
                } else if y >= height - 3 {
                    block = match biome {
                        DESERT | SAVANNA | BEACH | SAVANNA_PLATEAU
                            | WINDSWEPT_SAVANNA | DESERT_LAKES => 12,
                        BADLANDS => 217,
                        MANGROVE_SWAMP => 321,
                        _ => 3,
                    };
                } else {
                    let fy = y as f32;
                    let cave_a = noise.cave_a[y as usize];
                    let cave_b = noise.cave_b[y as usize];
                    let cavern = noise.cavern[y as usize];
                    // V1 stays bit-for-bit stable for existing worlds. V2 uses
                    // domain-warped fields for larger connected rooms and less uniform tunnels.
                    let (broad_cavern, winding_tunnel, spaghetti_tunnel) = if generation_version >= 5 {
                        let cave_gate = 0.665 + fy * 0.00035;
                        (
                            y > 8 && y < height - 8 && cavern > 0.70 && cave_b > -0.08,
                            y > 5 && y < height - 5 && cave_a > cave_gate && cave_b > 0.02,
                            y > 7 && y < height - 6 && cave_a > 0.57 && cave_b > 0.22 && cavern < 0.91,
                        )
                    } else {
                        let cave_gate = 0.645 + fy * 0.00050;
                        (
                            y > 9 && y < height - 9 && cavern > 0.67 && cave_b > -0.01,
                            y > 6 && y < height - 6 && cave_a > cave_gate && cave_b > 0.08,
                            y > 8 && y < height - 7 && cave_a > 0.54 && cave_b > 0.28 && cavern < 0.87,
                        )
                    };
                    if broad_cavern || winding_tunnel || spaghetti_tunnel {
                        block = 0;
                        let cave_climate = noise.cave_climate;
                        let cave_hash = |a: i32, b: i32, c: i32| -> u32 {
                            let coordinates = world_x.wrapping_mul(a)
                                .wrapping_add(world_z.wrapping_mul(b))
                                .wrapping_add(y.wrapping_mul(c)) as u32;
                            hash(seed ^ coordinates)
                        };
                        if y < 38 && biome == JUNGLE && cave_climate > 0.68
                            && cave_hash(31, 17, 7) % 17 == 0 {
                            block = 62;
                        } else if y < 30 && cave_climate > 0.77 && cavern > 0.62
                            && cave_hash(13, 29, 11) % 29 == 0 {
                            block = 298;
                        } else if y < 14 && cave_climate < -0.70 && cavern > 0.60
                            && cave_hash(19, 23, 5) % 31 == 0 {
                            block = 326;
                        }
                    } else {
                        let ore = noise.ore[y as usize];
                        if y < 17 {
                            if ore > 0.91 { block = 293; }
                            else if ore < -0.90 { block = 289; }
                            else if ore > 0.82 { block = 287; }
                            else if ore < -0.78 { block = 286; }
                            else if y < 14 && ore > 0.76 && cave_b < -0.4 { block = 290; }
                            else if ore < -0.83 && cave_b > 0.55 { block = 292; }
                            else if ore > 0.75 && cave_b > 0.55 { block = 291; }
                            else if ore > -0.74 && ore < -0.70 && cave_b < -0.25 { block = 288; }
                        } else {
                            if y < 18 && ore > 0.91 { block = 69; }
                            else if y < 27 && ore < -0.90 { block = 14; }
                            else if y < 42 && ore > 0.82 { block = 15; }
                            else if y < 55 && ore < -0.78 { block = 16; }
                            else if y < 31 && ore > 0.76 && cave_b < -0.4 { block = 91; }
                            else if y < 39 && ore < -0.83 && cave_b > 0.55 { block = 27; }
                            else if y < 58 && ore > 0.69 && ore < 0.73 { block = 284; }
                        }
                    }
                }

                if y == height && custom_surface[column_index] != 0 {
                    block = custom_surface[column_index];
                } else if y >= height - 3 && y < height && custom_filler[column_index] != 0 {
                    block = custom_filler[column_index];
                }
                output[voxel_index(x, y as usize, z)] = block;
                y += 1;
            }

            if height < SEA_LEVEL && matches!(biome,
                OCEAN | WARM_OCEAN | LUKEWARM_OCEAN | COLD_OCEAN
                | DEEP_OCEAN | DEEP_COLD_OCEAN | DEEP_FROZEN_OCEAN | DESERT_LAKES
                | SWAMP | MANGROVE_SWAMP | RIVER | BEACH) {
                for water_y in (height + 1)..=SEA_LEVEL {
                    output[voxel_index(x, water_y as usize, z)] = 9;
                }
            }
        }
    }
    1
}


/// Deterministically place trees, roots and biome ground cover after the base
/// voxel volume has been built. The chunk-local bounds prevent cross-chunk writes.
#[no_mangle]
pub unsafe extern "C" fn minefade_terrain_place_vegetation(
    seed: u32,
    chunk_x: i32,
    chunk_z: i32,
    columns: *const MfTerrainColumn,
    column_capacity: u32,
    output_blocks: *mut u16,
    output_capacity: u32,
) -> u8 {
    if columns.is_null() || column_capacity < COLUMN_COUNT as u32
        || output_blocks.is_null() || output_capacity < BLOCK_COUNT as u32 {
        return 0;
    }
    let Some(base_x) = chunk_x.checked_mul(CHUNK_SIZE as i32) else { return 0 };
    let Some(base_z) = chunk_z.checked_mul(CHUNK_SIZE as i32) else { return 0 };
    if base_x.checked_add(CHUNK_SIZE as i32 - 1).is_none()
        || base_z.checked_add(CHUNK_SIZE as i32 - 1).is_none() {
        return 0;
    }
    let columns = unsafe { slice::from_raw_parts(columns, COLUMN_COUNT) };
    let blocks = unsafe { slice::from_raw_parts_mut(output_blocks, BLOCK_COUNT) };

    for z in 0..CHUNK_SIZE {
        for x in 0..CHUNK_SIZE {
            let column_index = z * CHUNK_SIZE + x;
            let column = columns[column_index];
            let height = column.height.clamp(0, WORLD_HEIGHT as i32 - 1);
            let biome = column.biome;
            let world_x = base_x + x as i32;
            let world_z = base_z + z as i32;
            // Signed division intentionally matches C++ integer division toward zero.
            let hash_x = ((world_x / 7) as u32).wrapping_mul(0x045d_9f3b);
            let hash_z = ((world_z / 7) as u32).wrapping_mul(0x119d_e1f3);
            let cell_hash = hash(seed ^ hash_x ^ hash_z);
            let tree_cell = cell_hash.is_multiple_of(9) && x % 7 == 3 && z % 7 == 3;
            let forest_biome = matches!(
                biome, FOREST | PLAINS | SWAMP | TAIGA | BIRCH_FOREST
                    | DARK_FOREST | JUNGLE | CHERRY_GROVE | MANGROVE_SWAMP
                    | OLD_GROWTH_PINE_TAIGA | SNOWY_TAIGA | SAVANNA_PLATEAU | WINDSWEPT_SAVANNA
                    | REDWOOD_FOREST | AUTUMN_FOREST | ALPINE_GROVE
            );

            if tree_cell && forest_biome {
                let redwood = biome == REDWOOD_FOREST;
                let autumn = biome == AUTUMN_FOREST;
                let alpine = biome == ALPINE_GROVE;
                let trunk_height = (if biome == JUNGLE { 7 } else if biome == OLD_GROWTH_PINE_TAIGA { 6 }
                    else if redwood { 10 } else if alpine { 5 } else { 4 })
                    + ((cell_hash >> 9) % if redwood { 4 } else { 3 }) as i32;
                // The crown extends two blocks above the trunk; check its real
                // maximum rather than the old, too-small height+9 estimate.
                if height + trunk_height + 2 < WORLD_HEIGHT as i32 {
                    let cherry = biome == CHERRY_GROVE;
                    let mangrove = biome == MANGROVE_SWAMP;
                    let trunk: u16 = if cherry { 306 } else if mangrove { 314 }
                        else if redwood { REDWOOD_LOG } else if autumn { AUTUMN_LOG }
                        else if alpine { ALPINE_LOG } else { 17 };
                    let leaves: u16 = if cherry { 309 } else if mangrove { 317 }
                        else if redwood { REDWOOD_LEAVES } else if autumn { AUTUMN_LEAVES }
                        else if alpine { ALPINE_LEAVES }
                        else if biome == TAIGA || biome == DARK_FOREST || biome == OLD_GROWTH_PINE_TAIGA || biome == SNOWY_TAIGA { 202 } else { 24 };
                    for dy in 1..=trunk_height {
                        blocks[voxel_index(x, (height + dy) as usize, z)] = trunk;
                    }
                    let crown_radius: i32 = if biome == JUNGLE { 3 } else if redwood { 1 } else { 2 };
                    for dy in (trunk_height - 2)..=(trunk_height + 2) {
                        let layer_radius = if redwood {
                            1 + ((trunk_height + 2 - dy).max(0) / 4)
                        } else if alpine {
                            if dy >= trunk_height { 1 } else { 2 }
                        } else { crown_radius };
                        for dz in -layer_radius..=layer_radius {
                            for dx in -layer_radius..=layer_radius {
                                let radius = dx.abs() + dz.abs()
                                    + if dy == trunk_height + 2 { 1 } else { 0 };
                                if radius > layer_radius * 2 { continue; }
                                let lx = x as i32 + dx;
                                let lz = z as i32 + dz;
                                let ly = height + dy;
                                if lx >= 0 && lx < CHUNK_SIZE as i32
                                    && lz >= 0 && lz < CHUNK_SIZE as i32
                                    && ly >= 0 && ly < WORLD_HEIGHT as i32 {
                                    let index = voxel_index(lx as usize, ly as usize, lz as usize);
                                    if blocks[index] == 0 { blocks[index] = leaves; }
                                }
                            }
                        }
                    }
                    if mangrove && height > SEA_LEVEL - 1 {
                        for dx in -1i32..=1 {
                            for dz in -1i32..=1 {
                                if (dx == 0) != (dz == 0) {
                                    let lx = x as i32 + dx;
                                    let lz = z as i32 + dz;
                                    if lx >= 0 && lx < CHUNK_SIZE as i32
                                        && lz >= 0 && lz < CHUNK_SIZE as i32 {
                                        blocks[voxel_index(lx as usize, (height - 1) as usize, lz as usize)] = 320;
                                    }
                                }
                            }
                        }
                    }
                }
            }

            if height + 1 < WORLD_HEIGHT as i32 {
                let above = voxel_index(x, (height + 1) as usize, z);
                if cell_hash.is_multiple_of(31)
                    && matches!(biome, FOREST | PLAINS | BIRCH_FOREST | CHERRY_GROVE)
                    && blocks[above] == 0 {
                    blocks[above] = if cell_hash & 0x100 != 0 { 50 } else { 51 };
                }
                if biome == MUSHROOM_FIELDS && cell_hash.is_multiple_of(23) && blocks[above] == 0 {
                    blocks[above] = if cell_hash & 0x200 != 0 { 53 } else { 52 };
                }
            }

            if biome == ICE_SPIKES && height + 7 < WORLD_HEIGHT as i32 && cell_hash.is_multiple_of(41) {
                let spike = 3 + ((cell_hash >> 10) % 5) as i32;
                for dy in 1..=spike {
                    blocks[voxel_index(x, (height + dy) as usize, z)] =
                        if dy % 3 == 0 { 213 } else { 212 };
                }
            }
            if biome == BADLANDS && height + 4 < WORLD_HEIGHT as i32 && cell_hash.is_multiple_of(39) {
                for dy in 1..=3 {
                    blocks[voxel_index(x, (height + dy) as usize, z)] = 210;
                }
            }
            if cell_hash.is_multiple_of(127) && biome == MOUNTAINS && height + 2 < WORLD_HEIGHT as i32 {
                blocks[voxel_index(x, (height + 1) as usize, z)] = 4;
                if x + 1 < CHUNK_SIZE {
                    blocks[voxel_index(x + 1, (height + 1) as usize, z)] = 1;
                }
                if z + 1 < CHUNK_SIZE {
                    blocks[voxel_index(x, (height + 1) as usize, z + 1)] = 4;
                }
            }
            if matches!(biome, DESERT | SAVANNA | SAVANNA_PLATEAU | WINDSWEPT_SAVANNA)
                && height + 4 < WORLD_HEIGHT as i32 && cell_hash.is_multiple_of(47) {
                let cactus_height = 2 + ((cell_hash >> 8) % 3) as i32;
                for dy in 1..=cactus_height {
                    blocks[voxel_index(x, (height + dy) as usize, z)] = 99;
                }
            }
        }
    }
    1
}


/// Place deterministic natural ruins and mod-defined structures from a flat
/// snapshot. C++ resolves mod names to validated numeric IDs before crossing FFI.
#[no_mangle]
pub unsafe extern "C" fn minefade_terrain_place_structures(
    seed: u32,
    chunk_x: i32,
    chunk_z: i32,
    columns: *const MfTerrainColumn,
    column_capacity: u32,
    structures: *const MfTerrainStructureDefinition,
    structure_count: u32,
    structure_blocks: *const MfTerrainStructureBlock,
    structure_block_count: u32,
    output_blocks: *mut u16,
    output_capacity: u32,
    generate_structures: u8,
) -> u8 {
    if columns.is_null() || column_capacity < COLUMN_COUNT as u32
        || output_blocks.is_null() || output_capacity < BLOCK_COUNT as u32 {
        return 0;
    }
    let Some(base_x) = chunk_x.checked_mul(CHUNK_SIZE as i32) else { return 0 };
    let Some(base_z) = chunk_z.checked_mul(CHUNK_SIZE as i32) else { return 0 };
    if base_x.checked_add(CHUNK_SIZE as i32 - 1).is_none()
        || base_z.checked_add(CHUNK_SIZE as i32 - 1).is_none() {
        return 0;
    }
    if generate_structures == 0 { return 1; }
    if structure_count > 4096 || structure_block_count > 65536 { return 0; }
    if structure_count > 0 && structures.is_null() { return 0; }
    if structure_block_count > 0 && structure_blocks.is_null() { return 0; }

    let columns = unsafe { slice::from_raw_parts(columns, COLUMN_COUNT) };
    let structures: &[MfTerrainStructureDefinition] = if structure_count == 0 {
        &[]
    } else {
        unsafe { slice::from_raw_parts(structures, structure_count as usize) }
    };
    let structure_blocks: &[MfTerrainStructureBlock] = if structure_block_count == 0 {
        &[]
    } else {
        unsafe { slice::from_raw_parts(structure_blocks, structure_block_count as usize) }
    };
    let output = unsafe { slice::from_raw_parts_mut(output_blocks, BLOCK_COUNT) };

    // Validate snapshot ranges before modifying any voxel so malformed mod data
    // cannot leave a half-placed structure behind.
    for definition in structures {
        let Some(end) = (definition.first_block as usize)
            .checked_add(definition.block_count as usize) else { return 0 };
        if end > structure_blocks.len() { return 0; }
    }

    let center_index = (CHUNK_SIZE / 2) * CHUNK_SIZE + CHUNK_SIZE / 2;
    let center = columns[center_index];
    let dry_land = !matches!(
        center.biome, OCEAN | RIVER | BEACH | SWAMP | MANGROVE_SWAMP
    );
    let ruin_hash = hash(
        seed
            ^ (chunk_x as u32).wrapping_mul(0x9e37_79b9)
            ^ (chunk_z as u32).wrapping_mul(0x85eb_ca6b)
            ^ 0x5255_494e,
    );
    let ruin_base_y = center.height;
    if dry_land && ruin_base_y > SEA_LEVEL + 2
        && ruin_hash.is_multiple_of(9)
        && ruin_base_y + 4 < WORLD_HEIGHT as i32 {
        for z in 5..=11 {
            for x in 5..=11 {
                let north_south_wall = z == 5 || z == 11;
                let east_west_wall = x == 5 || x == 11;
                if !north_south_wall && !east_west_wall { continue; }
                let entrance = (north_south_wall && x == 8)
                    || (east_west_wall && z == 8);
                if entrance { continue; }
                let surface_y = columns[z * CHUNK_SIZE + x].height;
                if surface_y <= SEA_LEVEL || surface_y + 3 >= WORLD_HEIGHT as i32 { continue; }
                let wall_hash = hash(ruin_hash ^ (x as u32 * 31 + z as u32 * 17));
                let wall: u16 = if wall_hash.is_multiple_of(5) { 62 } else { 126 };
                output[voxel_index(x, (surface_y + 1) as usize, z)] = wall;
                let corner = (x == 5 || x == 11) && (z == 5 || z == 11);
                if corner && wall_hash & 1 == 0 {
                    output[voxel_index(x, (surface_y + 2) as usize, z)] = 62;
                }
            }
        }
        let altar_y = center.height;
        if altar_y > SEA_LEVEL && altar_y + 2 < WORLD_HEIGHT as i32 {
            output[voxel_index(8, (altar_y + 1) as usize, 8)] = 126;
            output[voxel_index(7, (altar_y + 1) as usize, 8)] = 62;
            output[voxel_index(9, (altar_y + 1) as usize, 8)] = 62;
            if ruin_hash & 2 != 0 {
                output[voxel_index(8, (altar_y + 1) as usize, 7)] = 126;
            }
        }
    }

    let anchor_y = center.height;
    for definition in structures {
        if definition.block_count == 0 || !definition.chance.is_finite() || definition.chance <= 0.0 { continue; }
        let roll = hash(definition.structure_hash) as f32 / u32::MAX as f32;
        if roll >= definition.chance { continue; }
        let start = definition.first_block as usize;
        let end = start + definition.block_count as usize;
        let blocks = &structure_blocks[start..end];
        let fits_chunk = blocks.iter().all(|block| {
            block.x >= -7 && block.x <= 7
                && block.z >= -7 && block.z <= 7
                && anchor_y + block.y as i32 >= 0
                && anchor_y + (block.y as i32) < WORLD_HEIGHT as i32
                && block.block_id != 0
        });
        if !fits_chunk { continue; }
        for block in blocks {
            let x = (CHUNK_SIZE as i32 / 2 + block.x as i32) as usize;
            let z = (CHUNK_SIZE as i32 / 2 + block.z as i32) as usize;
            let y = (anchor_y + block.y as i32) as usize;
            let index = voxel_index(x, y, z);
            if output[index] != 0 && definition.replace_existing == 0 { continue; }
            output[index] = block.block_id;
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
        assert!(a.biome <= DESERT_LAKES);
        assert!(a.temperature.is_finite() && a.humidity.is_finite());
        assert_ne!(a, sample_column(0x12345678, -123, 456, false));
    }

    #[test]
    fn unified_generation_v1_is_deterministic_bounded_and_version_independent() {
        for seed in [1u32, 42, 0x4d464445, 0x12345678] {
            for (x, z) in [(-512, -256), (-17, 33), (0, 0), (128, 512), (901, -733)] {
                let expected = sample_column(seed, x, z, false);
                assert_eq!(expected, sample_column(seed, x, z, false));
                assert!((5..=(WORLD_HEIGHT as i32 - 7)).contains(&expected.height));
                assert!(expected.temperature.is_finite() && expected.humidity.is_finite());
                let mut samples = [MfTerrainColumn::default(); 4];
                for (slot, metadata) in samples.iter_mut().zip([1u32, 2, 3, 4]) {
                    assert_eq!(unsafe {
                        minefade_terrain_sample_column(seed, x, z, metadata, 0, slot)
                    }, 1);
                }
                assert!(samples.iter().all(|sample| *sample == expected),
                    "save metadata must not select a different terrain algorithm");
            }
        }
        let flat = sample_column(42, -500, 900, true);
        assert_eq!(flat.biome, PLAINS);
        assert_eq!(flat.height, 3);
        assert_eq!(flat.temperature, 0.0);
        assert_eq!(flat.humidity, 0.0);
    }

    #[test]
    fn terrain_generation_v3_is_deterministic_and_keeps_v1_v2_dispatch_unchanged() {
        for seed in [1u32, 42, 0x4d464445, 0x12345678] {
            for (x, z) in [(-2048, -1024), (-17, 33), (0, 0), (128, 512), (901, -733), (4096, 2048)] {
                let v1 = sample_column_for_version(seed, x, z, false, 4);
                let v2 = sample_column_for_version(seed, x, z, false, 5);
                let v6 = sample_column_for_version(seed, x, z, false, 6);
                assert_eq!(v1, sample_column_v1(seed, x, z, false));
                assert_eq!(v2, sample_column_v2(seed, x, z, false));
                assert_eq!(v6, sample_column_v3(seed, x, z, false));
                assert!((5..=(WORLD_HEIGHT as i32 - 7)).contains(&v6.height));
                assert!((PLAINS..=ALPINE_GROVE).contains(&v6.biome));
                assert!(v6.temperature.is_finite() && v6.humidity.is_finite());
            }
        }
        let flat = sample_column_for_version(42, -500, 900, true, 6);
        assert_eq!(flat.biome, PLAINS);
        assert_eq!(flat.height, 3);
    }

    #[test]
    fn terrain_generation_v2_is_seed_stable_bounded_and_distinct_from_legacy() {
        let mut differs_from_v1 = false;
        for seed in [1u32, 42, 0x4d464445, 0x12345678] {
            for (x, z) in [(-512, -256), (-17, 33), (0, 0), (128, 512), (901, -733)] {
                let legacy = sample_column_for_version(seed, x, z, false, 4);
                let modern = sample_column_for_version(seed, x, z, false, 5);
                assert_eq!(modern, sample_column_for_version(seed, x, z, false, 5));
                assert!((5..=(WORLD_HEIGHT as i32 - 7)).contains(&modern.height));
                assert!(modern.temperature.is_finite() && modern.humidity.is_finite());
                differs_from_v1 |= modern != legacy;
            }
        }
        assert!(differs_from_v1, "generation version 5 must select the new terrain sampler");
        let flat_v2 = sample_column_for_version(42, -500, 900, true, 5);
        assert_eq!(flat_v2.height, 3);
        assert_eq!(flat_v2.biome, PLAINS);
    }

    #[test]
    fn terrain_v2_chunk_edges_match_single_column_sampling() {
        let seed = 0x4d464445;
        for (chunk_x, chunk_z, local_x, local_z) in [(-1, 2, 15, 0), (0, -1, 0, 15), (-2, -2, 15, 15)] {
            let world_x = chunk_x * CHUNK_SIZE as i32 + local_x;
            let world_z = chunk_z * CHUNK_SIZE as i32 + local_z;
            let mut columns = [MfTerrainColumn::default(); COLUMN_COUNT];
            let mut noise = vec![MfTerrainNoiseColumn::default(); COLUMN_COUNT];
            assert_eq!(unsafe {
                minefade_terrain_generate_chunk(
                    seed, chunk_x, chunk_z, 5, 0,
                    columns.as_mut_ptr(), COLUMN_COUNT as u32,
                    noise.as_mut_ptr(), COLUMN_COUNT as u32,
                )
            }, 1);
            let index = (local_z as usize) * CHUNK_SIZE + (local_x as usize);
            assert_eq!(columns[index], sample_column_for_version(seed, world_x, world_z, false, 5));
            assert!(noise[index].cave_a.iter().all(|value| value.is_finite()));
        }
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
                0x4d464445, -1, 2, 2, 0,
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
                    77, cx, 0, 2, 0, cols.as_mut_ptr(), COLUMN_COUNT as u32,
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
                1, 0, 0, 2, 0, columns.as_mut_ptr(), 1,
                core::ptr::null_mut(), 0,
            )
        }, 0);
        assert_eq!(unsafe {
            minefade_terrain_sample_column(1, 0, 0, 2, 0, core::ptr::null_mut())
        }, 0);
    }

    #[test]
    fn block_builder_is_deterministic_and_applies_surface_filler_and_water_rules() {
        let mut columns = [MfTerrainColumn::default(); COLUMN_COUNT];
        let noise = vec![MfTerrainNoiseColumn::default(); COLUMN_COUNT];
        let mut surface = [0u16; COLUMN_COUNT];
        let mut filler = [0u16; COLUMN_COUNT];
        let mut blocks_a = vec![0u16; BLOCK_COUNT];
        let mut blocks_b = vec![0u16; BLOCK_COUNT];
        for index in 0..COLUMN_COUNT {
            columns[index] = MfTerrainColumn {
                biome: PLAINS, reserved: [0; 3], height: 40,
                temperature: 0.0, humidity: 0.0,
            };
            surface[index] = 400;
            filler[index] = 401;
        }
        assert_eq!(unsafe {
            minefade_terrain_build_chunk(
                42, 0, 0, 2, columns.as_ptr(), COLUMN_COUNT as u32,
                noise.as_ptr(), COLUMN_COUNT as u32, surface.as_ptr(), filler.as_ptr(),
                COLUMN_COUNT as u32, blocks_a.as_mut_ptr(), BLOCK_COUNT as u32,
            )
        }, 1);
        assert_eq!(unsafe {
            minefade_terrain_build_chunk(
                77, -1, 2, 2, columns.as_ptr(), COLUMN_COUNT as u32,
                noise.as_ptr(), COLUMN_COUNT as u32, surface.as_ptr(), filler.as_ptr(),
                COLUMN_COUNT as u32, blocks_b.as_mut_ptr(), BLOCK_COUNT as u32,
            )
        }, 1);
        assert_eq!(blocks_a, blocks_b);
        assert_eq!(blocks_a[voxel_index(8, 40, 8)], 400);
        assert_eq!(blocks_a[voxel_index(8, 39, 8)], 401);
        assert_eq!(blocks_a[voxel_index(8, 37, 8)], 401);
        assert_eq!(blocks_a[voxel_index(8, 35, 8)], 1);
    }

    #[test]
    fn block_builder_fills_ocean_to_the_shared_waterline() {
        let mut columns = [MfTerrainColumn::default(); COLUMN_COUNT];
        let noise = vec![MfTerrainNoiseColumn::default(); COLUMN_COUNT];
        let surface = [0u16; COLUMN_COUNT];
        let filler = [0u16; COLUMN_COUNT];
        let mut blocks = vec![0u16; BLOCK_COUNT];
        for column in &mut columns {
            column.biome = OCEAN;
            column.height = 20;
        }
        assert_eq!(unsafe {
            minefade_terrain_build_chunk(
                12, 0, 0, 2, columns.as_ptr(), COLUMN_COUNT as u32,
                noise.as_ptr(), COLUMN_COUNT as u32, surface.as_ptr(), filler.as_ptr(),
                COLUMN_COUNT as u32, blocks.as_mut_ptr(), BLOCK_COUNT as u32,
            )
        }, 1);
        assert_eq!(blocks[voxel_index(4, 20, 4)], 12);
        assert_eq!(blocks[voxel_index(4, 21, 4)], 9);
        assert_eq!(blocks[voxel_index(4, 34, 4)], 9);
    }

    #[test]
    fn block_builder_rejects_short_or_null_buffers() {
        let columns = [MfTerrainColumn::default(); COLUMN_COUNT];
        let noise = vec![MfTerrainNoiseColumn::default(); COLUMN_COUNT];
        let surface = [0u16; COLUMN_COUNT];
        let filler = [0u16; COLUMN_COUNT];
        let mut blocks = vec![0u16; BLOCK_COUNT];
        assert_eq!(unsafe {
            minefade_terrain_build_chunk(
                1, 0, 0, 2, columns.as_ptr(), 1, noise.as_ptr(), COLUMN_COUNT as u32,
                surface.as_ptr(), filler.as_ptr(), COLUMN_COUNT as u32,
                blocks.as_mut_ptr(), BLOCK_COUNT as u32,
            )
        }, 0);
        assert_eq!(unsafe {
            minefade_terrain_build_chunk(
                1, 0, 0, 2, columns.as_ptr(), COLUMN_COUNT as u32, noise.as_ptr(),
                COLUMN_COUNT as u32, surface.as_ptr(), filler.as_ptr(),
                COLUMN_COUNT as u32, core::ptr::null_mut(), 0,
            )
        }, 0);
    }


    #[test]
    fn vegetation_is_seeded_stable_and_stays_inside_the_chunk_volume() {
        let mut columns = [MfTerrainColumn::default(); COLUMN_COUNT];
        let mut first = vec![0u16; BLOCK_COUNT];
        let mut second = vec![0u16; BLOCK_COUNT];
        for column in &mut columns {
            column.biome = PLAINS;
            column.height = 40;
        }
        for blocks in [&mut first, &mut second] {
            for z in 0..CHUNK_SIZE {
                for x in 0..CHUNK_SIZE {
                    blocks[voxel_index(x, 40, z)] = 2;
                }
            }
        }
        assert_eq!(unsafe {
            minefade_terrain_place_vegetation(
                42, 0, 0, columns.as_ptr(), COLUMN_COUNT as u32,
                first.as_mut_ptr(), BLOCK_COUNT as u32,
            )
        }, 1);
        assert_eq!(unsafe {
            minefade_terrain_place_vegetation(
                42, 0, 0, columns.as_ptr(), COLUMN_COUNT as u32,
                second.as_mut_ptr(), BLOCK_COUNT as u32,
            )
        }, 1);
        assert_eq!(first, second);
        assert!(first.iter().any(|block| *block == 50 || *block == 51));
        assert_eq!(first.len(), BLOCK_COUNT);
    }

    #[test]
    fn vegetation_rejects_invalid_buffers_and_overflowing_chunk_coordinates() {
        let columns = [MfTerrainColumn::default(); COLUMN_COUNT];
        let mut blocks = vec![0u16; BLOCK_COUNT];
        assert_eq!(unsafe {
            minefade_terrain_place_vegetation(
                1, 0, 0, columns.as_ptr(), 1, blocks.as_mut_ptr(), BLOCK_COUNT as u32,
            )
        }, 0);
        assert_eq!(unsafe {
            minefade_terrain_place_vegetation(
                1, i32::MAX / CHUNK_SIZE as i32 + 1, 0, columns.as_ptr(),
                COLUMN_COUNT as u32, blocks.as_mut_ptr(), BLOCK_COUNT as u32,
            )
        }, 0);
    }


    #[test]
    fn structure_stage_places_seeded_ruins_and_mod_snapshot_blocks() {
        assert_eq!(core::mem::size_of::<MfTerrainStructureDefinition>(), 20);
        assert_eq!(core::mem::size_of::<MfTerrainStructureBlock>(), 8);
        let mut columns = [MfTerrainColumn::default(); COLUMN_COUNT];
        let mut blocks = vec![0u16; BLOCK_COUNT];
        for column in &mut columns {
            column.biome = PLAINS;
            column.height = 40;
        }
        for z in 0..CHUNK_SIZE {
            for x in 0..CHUNK_SIZE {
                blocks[voxel_index(x, 40, z)] = 2;
            }
        }
        let definitions = [MfTerrainStructureDefinition {
            structure_hash: 0,
            chance: 1.0,
            first_block: 0,
            block_count: 1,
            replace_existing: 0,
            reserved: [0; 3],
        }];
        let structure_blocks = [MfTerrainStructureBlock {
            x: 0, y: 2, z: 0, block_id: 500,
        }];
        assert_eq!(unsafe {
            minefade_terrain_place_structures(
                1, -20, -18, columns.as_ptr(), COLUMN_COUNT as u32,
                definitions.as_ptr(), definitions.len() as u32,
                structure_blocks.as_ptr(), structure_blocks.len() as u32,
                blocks.as_mut_ptr(), BLOCK_COUNT as u32, 1,
            )
        }, 1);
        assert!(matches!(blocks[voxel_index(5, 41, 5)], 62 | 126));
        assert_eq!(blocks[voxel_index(8, 42, 8)], 500);
    }

    #[test]
    fn structure_stage_rejects_invalid_snapshot_ranges_without_writing() {
        let columns = [MfTerrainColumn::default(); COLUMN_COUNT];
        let mut blocks = vec![0u16; BLOCK_COUNT];
        let definitions = [MfTerrainStructureDefinition {
            structure_hash: 0,
            chance: 1.0,
            first_block: 4,
            block_count: 2,
            replace_existing: 0,
            reserved: [0; 3],
        }];
        let structure_blocks = [MfTerrainStructureBlock::default(); 1];
        assert_eq!(unsafe {
            minefade_terrain_place_structures(
                1, 0, 0, columns.as_ptr(), COLUMN_COUNT as u32,
                definitions.as_ptr(), 1, structure_blocks.as_ptr(), 1,
                blocks.as_mut_ptr(), BLOCK_COUNT as u32, 1,
            )
        }, 0);
        assert!(blocks.iter().all(|block| *block == 0));
    }


    #[test]
    fn structure_stage_never_places_blocks_across_chunk_boundaries() {
        let mut columns = [MfTerrainColumn::default(); COLUMN_COUNT];
        let mut blocks = vec![0u16; BLOCK_COUNT];
        for column in &mut columns {
            column.biome = PLAINS;
            column.height = 40;
        }
        let definitions = [MfTerrainStructureDefinition {
            structure_hash: 0,
            chance: 1.0,
            first_block: 0,
            block_count: 1,
            replace_existing: 1,
            reserved: [0; 3],
        }];
        let crossing_block = [MfTerrainStructureBlock {
            x: 8, y: 2, z: 0, block_id: 500,
        }];
        assert_eq!(unsafe {
            minefade_terrain_place_structures(
                1, 0, 0, columns.as_ptr(), COLUMN_COUNT as u32,
                definitions.as_ptr(), 1, crossing_block.as_ptr(), 1,
                blocks.as_mut_ptr(), BLOCK_COUNT as u32, 1,
            )
        }, 1);
        assert!(blocks.iter().all(|block| *block == 0));
    }

}
