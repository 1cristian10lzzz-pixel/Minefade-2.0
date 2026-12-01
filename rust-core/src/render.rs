//! Platform-independent visibility primitives for Minefade Render 2.0.
//!
//! Rust owns conservative chunk visibility decisions. OpenGL ES resource creation,
//! uploads and draw submission remain in the Android adapter until the GPU backend
//! is migrated and validated independently.

#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Aabb {
    pub min: [f32; 3],
    pub max: [f32; 3],
}

#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Plane {
    pub normal: [f32; 3],
    pub distance: f32,
}

impl Aabb {
    pub fn is_well_formed(self) -> bool {
        (0..3).all(|axis| {
            self.min[axis].is_finite()
                && self.max[axis].is_finite()
                && self.min[axis] <= self.max[axis]
        })
    }
}

/// Conservative positive-vertex frustum test. Invalid input is treated as
/// visible, never culled, so corrupt camera data cannot make terrain disappear.
pub fn aabb_visible(bounds: Aabb, planes: &[Plane; 6], frustum_valid: bool, margin: f32) -> bool {
    if !frustum_valid || !bounds.is_well_formed() {
        return true;
    }
    let margin = if margin.is_finite() { margin.clamp(0.0, 8.0) } else { 1.0 };
    for plane in planes {
        if !plane.normal.iter().all(|v| v.is_finite()) || !plane.distance.is_finite() {
            return true;
        }
        let length_sq = plane.normal[0] * plane.normal[0]
            + plane.normal[1] * plane.normal[1]
            + plane.normal[2] * plane.normal[2];
        if !length_sq.is_finite() || length_sq < 1.0e-12 {
            return true;
        }
        let inverse_length = length_sq.sqrt().recip();
        let nx = plane.normal[0] * inverse_length;
        let ny = plane.normal[1] * inverse_length;
        let nz = plane.normal[2] * inverse_length;
        let d = plane.distance * inverse_length;
        let px = if nx >= 0.0 { bounds.max[0] + margin } else { bounds.min[0] - margin };
        let py = if ny >= 0.0 { bounds.max[1] + margin } else { bounds.min[1] - margin };
        let pz = if nz >= 0.0 { bounds.max[2] + margin } else { bounds.min[2] - margin };
        if nx * px + ny * py + nz * pz + d < 0.0 {
            return false;
        }
    }
    true
}

/// Selects a stable LOD tier from squared camera distance. The caller must
/// advertise only tiers that have valid geometry and stitched boundaries.
/// 0 = full detail, 1 = medium, 2 = far, 3 = no compatible LOD (use full detail).
pub fn select_lod(distance_squared: f32, medium_distance: f32, far_distance: f32,
                  available_mask: u8) -> u8 {
    if !distance_squared.is_finite() || distance_squared < 0.0 {
        return 0;
    }
    let medium = if medium_distance.is_finite() { medium_distance.max(0.0) } else { 128.0 };
    let far = if far_distance.is_finite() { far_distance.max(medium) } else { 256.0 };
    if distance_squared >= far * far && available_mask & (1 << 2) != 0 {
        2
    } else if distance_squared >= medium * medium && available_mask & (1 << 1) != 0 {
        1
    } else {
        0
    }
}

pub unsafe fn render_aabb_visible_ffi(
    bounds: *const f32,
    planes: *const f32,
    frustum_valid: u8,
    margin: f32,
) -> u8 {
    if bounds.is_null() || planes.is_null() {
        return 1;
    }
    let b = core::slice::from_raw_parts(bounds, 6);
    let p = core::slice::from_raw_parts(planes, 24);
    let bounds = Aabb {
        min: [b[0], b[1], b[2]],
        max: [b[3], b[4], b[5]],
    };
    let mut extracted = [Plane::default(); 6];
    for (index, plane) in extracted.iter_mut().enumerate() {
        let offset = index * 4;
        *plane = Plane {
            normal: [p[offset], p[offset + 1], p[offset + 2]],
            distance: p[offset + 3],
        };
    }
    aabb_visible(bounds, &extracted, frustum_valid != 0, margin) as u8
}

#[cfg(test)]
mod tests {
    use super::*;

    fn cube_frustum() -> [Plane; 6] {
        [
            Plane { normal: [1.0, 0.0, 0.0], distance: 10.0 },
            Plane { normal: [-1.0, 0.0, 0.0], distance: 10.0 },
            Plane { normal: [0.0, 1.0, 0.0], distance: 10.0 },
            Plane { normal: [0.0, -1.0, 0.0], distance: 10.0 },
            Plane { normal: [0.0, 0.0, 1.0], distance: 10.0 },
            Plane { normal: [0.0, 0.0, -1.0], distance: 10.0 },
        ]
    }

    #[test]
    fn accepts_inside_and_intersecting_bounds() {
        let f = cube_frustum();
        assert!(aabb_visible(Aabb { min: [-1.0; 3], max: [1.0; 3] }, &f, true, 0.0));
        assert!(aabb_visible(Aabb { min: [10.5, 0.0, 0.0], max: [12.0, 1.0, 1.0] }, &f, true, 1.0));
    }

    #[test]
    fn rejects_bounds_outside_any_frustum_plane() {
        let f = cube_frustum();
        assert!(!aabb_visible(Aabb { min: [12.0, 0.0, 0.0], max: [14.0, 1.0, 1.0] }, &f, true, 0.0));
    }

    #[test]
    fn invalid_camera_or_bounds_fail_open() {
        let f = cube_frustum();
        assert!(aabb_visible(Aabb { min: [f32::NAN, 0.0, 0.0], max: [1.0; 3] }, &f, true, 0.0));
        assert!(aabb_visible(Aabb::default(), &f, false, 0.0));
    }

    #[test]
    fn normalizes_planes_and_clamps_margin() {
        let mut f = cube_frustum();
        f[0].normal = [4.0, 0.0, 0.0];
        f[0].distance = 40.0;
        let outside = Aabb { min: [12.0, 0.0, 0.0], max: [14.0, 1.0, 1.0] };
        assert!(!aabb_visible(outside, &f, true, -5.0));
        assert!(!aabb_visible(outside, &f, true, f32::INFINITY));
        assert!(aabb_visible(outside, &f, true, 8.0));
    }

    #[test]
    fn lod_uses_only_available_geometry() {
        assert_eq!(select_lod(300.0 * 300.0, 96.0, 192.0, 0b110), 2);
        assert_eq!(select_lod(300.0 * 300.0, 96.0, 192.0, 0b010), 1);
        assert_eq!(select_lod(300.0 * 300.0, 96.0, 192.0, 0), 0);
    }
}
