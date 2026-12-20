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
#[cfg(test)]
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


/// Compares the source chunk and its four horizontal halo revisions. A stale
/// worker result must never replace a newer mesh after a block edit.
pub fn mesh_revisions_match(captured: &[u64; 5], current: &[u64; 5]) -> bool {
    captured == current
}

/// # Safety
/// Non-null pointers must each reference a readable, aligned array of five initialized u64 values.
pub(crate) unsafe fn render_mesh_revisions_match_ffi(
    captured: *const u64,
    current: *const u64,
) -> u8 {
    if captured.is_null() || current.is_null() { return 0; }
    let captured = unsafe { &*captured.cast::<[u64; 5]>() };
    let current = unsafe { &*current.cast::<[u64; 5]>() };
    mesh_revisions_match(captured, current) as u8
}

pub(crate) unsafe fn render_aabb_visible_ffi(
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


const MESH_CHUNK_SIZE: usize = 16;
const MESH_WORLD_HEIGHT: usize = 96;
const MESH_HALO_SIZE: usize = 18;
const MESH_HALO_LEN: usize = MESH_HALO_SIZE * MESH_WORLD_HEIGHT * MESH_HALO_SIZE;

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct MfRenderBlockInfo {
    pub id: u16,
    // bit 0: complete opaque cube; bit 1: transparent/fluid
    pub flags: u16,
    pub tile_top: u16,
    pub tile_side: u16,
    pub tile_bottom: u16,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct MfRenderVertex {
    pub x: f32, pub y: f32, pub z: f32,
    pub nx: f32, pub ny: f32, pub nz: f32,
    pub r: f32, pub g: f32, pub b: f32,
    pub u: f32, pub v: f32, pub atlas_tile: f32,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct MfRenderMeshBuffer {
    pub vertices: *mut MfRenderVertex,
    pub length: usize,
    pub capacity: usize,
}

impl Default for MfRenderMeshBuffer {
    fn default() -> Self { Self { vertices: core::ptr::null_mut(), length: 0, capacity: 0 } }
}

fn mesh_face_shade(face: usize) -> [f32; 3] {
    match face {
        2 => [1.0, 1.0, 1.0],
        3 => [0.88, 0.88, 0.88],
        0 | 1 => [0.94, 0.94, 0.94],
        _ => [0.97, 0.97, 0.97],
    }
}

fn mesh_add_face(out: &mut Vec<MfRenderVertex>, p: [[f32; 3]; 4],
                 color: [f32; 3], tile: u16, repeat_u: f32, repeat_v: f32) {
    let ab = [p[1][0]-p[0][0], p[1][1]-p[0][1], p[1][2]-p[0][2]];
    let ac = [p[2][0]-p[0][0], p[2][1]-p[0][1], p[2][2]-p[0][2]];
    let cross = [ab[1]*ac[2]-ab[2]*ac[1], ab[2]*ac[0]-ab[0]*ac[2], ab[0]*ac[1]-ab[1]*ac[0]];
    let length = (cross[0]*cross[0]+cross[1]*cross[1]+cross[2]*cross[2]).max(0.0001).sqrt();
    let normal = [cross[0]/length, cross[1]/length, cross[2]/length];
    let uv = [[0.0,0.0],[repeat_u,0.0],[repeat_u,repeat_v],[0.0,repeat_v]];
    for index in [0usize,1,2,0,2,3] {
        let v = p[index];
        out.push(MfRenderVertex {
            x:v[0],y:v[1],z:v[2], nx:normal[0],ny:normal[1],nz:normal[2],
            r:color[0],g:color[1],b:color[2],u:uv[index][0],v:uv[index][1],
            atlas_tile:tile as f32,
        });
    }
}

#[derive(Clone, Copy, Default)]
struct MeshFaceCell { tile: u16, visible: bool }

fn build_opaque_chunk_mesh(halo: &[u16], definitions: &[MfRenderBlockInfo],
                           chunk_x: i32, chunk_z: i32) -> Vec<MfRenderVertex> {
    use std::collections::HashMap;
    let mut lookup = HashMap::<u16, MfRenderBlockInfo>::with_capacity(definitions.len());
    for definition in definitions { lookup.insert(definition.id, *definition); }
    let block_at = |x: i32, y: i32, z: i32| -> u16 {
        if y < 0 || y >= MESH_WORLD_HEIGHT as i32
            || x < -1 || x > MESH_CHUNK_SIZE as i32
            || z < -1 || z > MESH_CHUNK_SIZE as i32 { return 0; }
        let index = (y as usize * MESH_HALO_SIZE + (z + 1) as usize) * MESH_HALO_SIZE
            + (x + 1) as usize;
        halo[index]
    };
    let opaque_cube = |id: u16| -> bool {
        lookup.get(&id).map(|v| v.flags & 1 != 0).unwrap_or(false)
    };
    let tile_for = |id: u16, face: usize| -> u16 {
        lookup.get(&id).map(|v| match face {
            2 => v.tile_top, 3 => v.tile_bottom, _ => v.tile_side,
        }).unwrap_or(0)
    };
    // Restrict all six face passes to the occupied vertical interval. Most
    // terrain chunks do not contain blocks up to the world ceiling; scanning
    // 96 empty layers for every face wastes CPU on mobile during exploration.
    let mut min_y = MESH_WORLD_HEIGHT;
    let mut max_y = 0usize;
    for y in 0..MESH_WORLD_HEIGHT {
        let mut occupied_layer = false;
        for z in 0..MESH_CHUNK_SIZE {
            for x in 0..MESH_CHUNK_SIZE {
                if block_at(x as i32, y as i32, z as i32) != 0 {
                    occupied_layer = true;
                    break;
                }
            }
            if occupied_layer { break; }
        }
        if occupied_layer {
            min_y = min_y.min(y);
            max_y = max_y.max(y);
        }
    }
    if min_y == MESH_WORLD_HEIGHT { return Vec::new(); }
    let height_range = max_y - min_y + 1;

    let mut output = Vec::with_capacity(4096);
    let base_x = chunk_x * MESH_CHUNK_SIZE as i32;
    let base_z = chunk_z * MESH_CHUNK_SIZE as i32;
    let offsets = [[1,0,0],[-1,0,0],[0,1,0],[0,-1,0],[0,0,1],[0,0,-1]];

    for (face, offset) in offsets.iter().enumerate() {
        let (slice_count, mask_u, mask_v) = match face {
            0 | 1 => (MESH_CHUNK_SIZE, height_range, MESH_CHUNK_SIZE),
            2 | 3 => (height_range, MESH_CHUNK_SIZE, MESH_CHUNK_SIZE),
            _ => (MESH_CHUNK_SIZE, height_range, MESH_CHUNK_SIZE),
        };
        let mut mask = vec![MeshFaceCell::default(); mask_u * mask_v];
        for slice in 0..slice_count {
            mask.fill(MeshFaceCell::default());
            for u in 0..mask_u {
                for v in 0..mask_v {
                    let (x,y,z) = match face {
                        0 | 1 => (slice as i32, (u + min_y) as i32, v as i32),
                        2 | 3 => (u as i32, (slice + min_y) as i32, v as i32),
                        _ => (v as i32, (u + min_y) as i32, slice as i32),
                    };
                    let block = block_at(x,y,z);
                    if block == 0 || !opaque_cube(block) { continue; }
                    let neighbor = block_at(x + offset[0], y + offset[1], z + offset[2]);
                    if opaque_cube(neighbor) { continue; }
                    mask[u * mask_v + v] = MeshFaceCell { tile: tile_for(block, face), visible: true };
                }
            }
            for u in 0..mask_u {
                for v in 0..mask_v {
                    let index = u * mask_v + v;
                    if !mask[index].visible { continue; }
                    let tile = mask[index].tile;
                    let mut width = 1usize;
                    while u + width < mask_u {
                        let next = mask[(u + width) * mask_v + v];
                        if !next.visible || next.tile != tile { break; }
                        width += 1;
                    }
                    let mut height = 1usize;
                    'grow: while v + height < mask_v {
                        for du in 0..width {
                            let next = mask[(u + du) * mask_v + v + height];
                            if !next.visible || next.tile != tile { break 'grow; }
                        }
                        height += 1;
                    }
                    // The mask stores only the occupied vertical interval.
                    // Restore min_y when converting mask coordinates back to world
                    // coordinates; otherwise elevated terrain is emitted at y=0 and
                    // cavity faces above the surface are displaced.
                    let (x,y,z) = match face {
                        0 | 1 => (slice as i32, (u + min_y) as i32, v as i32),
                        2 | 3 => (u as i32, (slice + min_y) as i32, v as i32),
                        _ => (v as i32, (u + min_y) as i32, slice as i32),
                    };
                    let (p0, axis_u, axis_v) = match face {
                        0 => ([base_x+x+1,y,base_z+z], [0,1,0], [0,0,1]),
                        1 => ([base_x+x,y,base_z+z+height as i32], [0,1,0], [0,0,-1]),
                        2 => ([base_x+x,y+1,base_z+z+height as i32], [1,0,0], [0,0,-1]),
                        3 => ([base_x+x,y,base_z+z], [1,0,0], [0,0,1]),
                        4 => ([base_x+x+height as i32,y,base_z+z+1], [0,1,0], [-1,0,0]),
                        _ => ([base_x+x,y,base_z+z], [0,1,0], [1,0,0]),
                    };
                    let p0 = [p0[0] as f32,p0[1] as f32,p0[2] as f32];
                    let p1 = [p0[0]+axis_u[0] as f32*width as f32,
                              p0[1]+axis_u[1] as f32*width as f32,
                              p0[2]+axis_u[2] as f32*width as f32];
                    let p3 = [p0[0]+axis_v[0] as f32*height as f32,
                              p0[1]+axis_v[1] as f32*height as f32,
                              p0[2]+axis_v[2] as f32*height as f32];
                    let p2 = [p1[0]+axis_v[0] as f32*height as f32,
                              p1[1]+axis_v[1] as f32*height as f32,
                              p1[2]+axis_v[2] as f32*height as f32];
                    mesh_add_face(&mut output, [p0,p1,p2,p3], mesh_face_shade(face),
                                  tile, width as f32, height as f32);
                    for du in 0..width {
                        for dv in 0..height {
                            mask[(u+du)*mask_v+v+dv].visible = false;
                        }
                    }
                }
            }
        }
    }
    output
}

#[no_mangle]
pub unsafe extern "C" fn minefade_render_build_opaque_mesh(
    halo: *const u16, halo_length: usize,
    definitions: *const MfRenderBlockInfo, definition_count: usize,
    chunk_x: i32, chunk_z: i32, output: *mut MfRenderMeshBuffer,
) -> u8 {
    if halo.is_null() || output.is_null() || halo_length != MESH_HALO_LEN
        || definition_count > 65536 || (definition_count > 0 && definitions.is_null()) {
        return 0;
    }
    let halo = core::slice::from_raw_parts(halo, halo_length);
    let definitions = if definition_count == 0 { &[] } else {
        core::slice::from_raw_parts(definitions, definition_count)
    };
    let mut vertices = build_opaque_chunk_mesh(halo, definitions, chunk_x, chunk_z);
    let buffer = output.as_mut().unwrap();
    buffer.vertices = vertices.as_mut_ptr();
    buffer.length = vertices.len();
    buffer.capacity = vertices.capacity();
    core::mem::forget(vertices);
    1
}

#[no_mangle]
pub unsafe extern "C" fn minefade_render_free_mesh(output: *mut MfRenderMeshBuffer) {
    let Some(buffer) = output.as_mut() else { return; };
    if !buffer.vertices.is_null() && buffer.capacity >= buffer.length {
        drop(Vec::from_raw_parts(buffer.vertices, buffer.length, buffer.capacity));
    }
    *buffer = MfRenderMeshBuffer::default();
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

    fn empty_halo() -> Vec<u16> { vec![0; MESH_HALO_LEN] }
    fn set_halo(halo: &mut [u16], x: i32, y: usize, z: i32, id: u16) {
        let index = (y * MESH_HALO_SIZE + (z + 1) as usize) * MESH_HALO_SIZE + (x + 1) as usize;
        halo[index] = id;
    }

    #[test]
    fn rust_mesher_skips_empty_chunks_without_emitting_geometry() {
        let halo = empty_halo();
        let defs = [MfRenderBlockInfo { id: 1, flags: 1, tile_top: 1, tile_side: 1, tile_bottom: 1 }];
        assert!(build_opaque_chunk_mesh(&halo, &defs, 0, 0).is_empty());
    }

    #[test]
    fn rust_mesher_preserves_high_altitude_blocks_after_vertical_range_culling() {
        let mut halo = empty_halo();
        set_halo(&mut halo, 3, 75, 4, 1);
        let defs = [MfRenderBlockInfo { id: 1, flags: 1, tile_top: 7, tile_side: 8, tile_bottom: 9 }];
        let mesh = build_opaque_chunk_mesh(&halo, &defs, 0, 0);
        assert_eq!(mesh.len(), 36);
        assert!(mesh.iter().all(|vertex| vertex.y >= 75.0 && vertex.y <= 76.0));
    }

    #[test]
    fn rust_mesh_revision_ffi_rejects_null_and_accepts_equal_stamps() {
        let revisions = [1u64, 2, 3, 4, 5];
        unsafe {
            assert_eq!(render_mesh_revisions_match_ffi(core::ptr::null(), revisions.as_ptr()), 0);
            assert_eq!(render_mesh_revisions_match_ffi(revisions.as_ptr(), revisions.as_ptr()), 1);
        }
    }

    #[test]
    fn rust_mesher_emits_six_faces_for_one_opaque_cube() {
        let mut halo = empty_halo();
        set_halo(&mut halo, 0, 0, 0, 1);
        let defs = [MfRenderBlockInfo { id: 1, flags: 1, tile_top: 7, tile_side: 8, tile_bottom: 9 }];
        let mesh = build_opaque_chunk_mesh(&halo, &defs, 0, 0);
        assert_eq!(mesh.len(), 36);
        assert!(mesh.iter().all(|vertex| vertex.atlas_tile == 7.0
            || vertex.atlas_tile == 8.0 || vertex.atlas_tile == 9.0));
    }

    #[test]
    fn rust_mesher_merges_adjacent_cubes_and_hides_shared_faces() {
        let mut halo = empty_halo();
        set_halo(&mut halo, 0, 0, 0, 1);
        set_halo(&mut halo, 1, 0, 0, 1);
        let defs = [MfRenderBlockInfo { id: 1, flags: 1, tile_top: 7, tile_side: 8, tile_bottom: 9 }];
        let mesh = build_opaque_chunk_mesh(&halo, &defs, 0, 0);
        assert_eq!(mesh.len(), 36, "two adjacent cubes should collapse to six greedy quads");
    }

    #[test]
    fn rust_mesher_respects_neighbor_halo_at_chunk_edge() {
        let mut halo = empty_halo();
        set_halo(&mut halo, 0, 0, 0, 1);
        set_halo(&mut halo, -1, 0, 0, 2);
        let defs = [
            MfRenderBlockInfo { id: 1, flags: 1, tile_top: 1, tile_side: 1, tile_bottom: 1 },
            MfRenderBlockInfo { id: 2, flags: 1, tile_top: 2, tile_side: 2, tile_bottom: 2 },
        ];
        let mesh = build_opaque_chunk_mesh(&halo, &defs, 0, 0);
        assert_eq!(mesh.len(), 30, "opaque neighbor in halo hides the shared chunk-edge face");
    }


    fn face_oracle(halo: &[u16], opaque_ids: &[u16]) -> std::collections::HashSet<(u8, i32, i32, i32)> {
        let mut faces = std::collections::HashSet::new();
        let is_opaque = |id: u16| opaque_ids.contains(&id);
        let read = |x: i32, y: i32, z: i32| -> u16 {
            if !(0..MESH_WORLD_HEIGHT as i32).contains(&y)
                || !(-1..=16).contains(&x) || !(-1..=16).contains(&z) {
                return 0;
            }
            halo[(y as usize * MESH_HALO_SIZE + (z + 1) as usize) * MESH_HALO_SIZE
                + (x + 1) as usize]
        };
        let dirs = [[1,0,0],[-1,0,0],[0,1,0],[0,-1,0],[0,0,1],[0,0,-1]];
        for y in 0..MESH_WORLD_HEIGHT as i32 {
            for z in 0..16 {
                for x in 0..16 {
                    let id = read(x, y, z);
                    if !is_opaque(id) { continue; }
                    for (face, d) in dirs.iter().enumerate() {
                        if is_opaque(read(x+d[0], y+d[1], z+d[2])) { continue; }
                        let key = match face {
                            0 => (face as u8, x+1, y, z),
                            1 => (face as u8, x, y, z),
                            2 => (face as u8, y+1, x, z),
                            3 => (face as u8, y, x, z),
                            4 => (face as u8, z+1, x, y),
                            _ => (face as u8, z, x, y),
                        };
                        faces.insert(key);
                    }
                }
            }
        }
        faces
    }

    fn emitted_unit_faces(mesh: &[MfRenderVertex]) -> std::collections::HashSet<(u8, i32, i32, i32)> {
        use std::collections::HashSet;
        assert_eq!(mesh.len() % 6, 0, "each emitted quad must contain two triangles");
        let mut faces = HashSet::new();
        let mut emitted = 0usize;
        let (quads, remainder) = mesh.as_chunks::<6>();
        assert!(remainder.is_empty(), "each emitted quad must contain two triangles");
        for quad in quads {
            let p = [
                [quad[0].x, quad[0].y, quad[0].z],
                [quad[1].x, quad[1].y, quad[1].z],
                [quad[2].x, quad[2].y, quad[2].z],
                [quad[5].x, quad[5].y, quad[5].z],
            ];
            let ab = [p[1][0]-p[0][0], p[1][1]-p[0][1], p[1][2]-p[0][2]];
            let ac = [p[2][0]-p[0][0], p[2][1]-p[0][1], p[2][2]-p[0][2]];
            let n = [ab[1]*ac[2]-ab[2]*ac[1], ab[2]*ac[0]-ab[0]*ac[2], ab[0]*ac[1]-ab[1]*ac[0]];
            let axis = if n[0].abs() > 0.5 { 0 } else if n[1].abs() > 0.5 { 1 } else { 2 };
            let sign = if n[axis] > 0.0 { 1.0 } else { -1.0 };
            let face = match (axis, sign > 0.0) {
                (0, true) => 0u8, (0, false) => 1u8,
                (1, true) => 2u8, (1, false) => 3u8,
                (2, true) => 4u8, _ => 5u8,
            };
            let plane = p.iter().map(|v| v[axis]).sum::<f32>() / 4.0;
            let plane = plane.round() as i32;
            let (u_axis, v_axis) = match axis { 0 => (1usize,2usize), 1 => (0usize,2usize), _ => (0usize,1usize) };
            let min_u = p.iter().map(|v| v[u_axis]).fold(f32::INFINITY, f32::min).round() as i32;
            let max_u = p.iter().map(|v| v[u_axis]).fold(f32::NEG_INFINITY, f32::max).round() as i32;
            let min_v = p.iter().map(|v| v[v_axis]).fold(f32::INFINITY, f32::min).round() as i32;
            let max_v = p.iter().map(|v| v[v_axis]).fold(f32::NEG_INFINITY, f32::max).round() as i32;
            assert!(max_u > min_u && max_v > min_v, "degenerate greedy quad");
            for u in min_u..max_u {
                for v in min_v..max_v {
                    assert!(faces.insert((face, plane, u, v)), "duplicate emitted face");
                    emitted += 1;
                }
            }
        }
        assert_eq!(emitted, faces.len(), "greedy rectangles must not overlap");
        faces
    }

    #[test]
    fn greedy_mesh_matches_face_oracle_for_full_solid_column() {
        let mut halo = empty_halo();
        for y in 0..MESH_WORLD_HEIGHT {
            for z in 0..16 {
                for x in 0..16 {
                    set_halo(&mut halo, x, y, z, 1);
                }
            }
        }
        let defs = [MfRenderBlockInfo { id: 1, flags: 1, tile_top: 7, tile_side: 8, tile_bottom: 9 }];
        let mesh = build_opaque_chunk_mesh(&halo, &defs, 0, 0);
        let expected = face_oracle(&halo, &[1]);
        assert_eq!(emitted_unit_faces(&mesh), expected);
        assert_eq!(mesh.len(), 36, "a uniform solid column should collapse to six quads");
    }

    #[test]
    fn greedy_mesh_matches_face_oracle_for_deterministic_mixed_chunks() {
        let mut halo = empty_halo();
        let mut state = 0xC001D00Du32;
        for y in 0..MESH_WORLD_HEIGHT {
            for z in 0..16 {
                for x in 0..16 {
                    state = state.wrapping_mul(1664525).wrapping_add(1013904223);
                    if (state >> 28) < 5 {
                        set_halo(&mut halo, x, y, z, if state & 1 == 0 { 1 } else { 2 });
                    }
                }
            }
        }
        // Add occupied voxels to every side of the one-cell halo. They must
        // hide only the matching boundary faces, never faces deeper in the chunk.
        for y in [0usize, 1, 47, 95] {
            for k in 0..16 {
                set_halo(&mut halo, -1, y, k, 2);
                set_halo(&mut halo, 16, y, k, 1);
                set_halo(&mut halo, k, y, -1, 1);
                set_halo(&mut halo, k, y, 16, 2);
            }
        }
        let defs = [
            MfRenderBlockInfo { id: 1, flags: 1, tile_top: 7, tile_side: 8, tile_bottom: 9 },
            MfRenderBlockInfo { id: 2, flags: 1, tile_top: 17, tile_side: 18, tile_bottom: 19 },
        ];
        let mesh = build_opaque_chunk_mesh(&halo, &defs, 0, 0);
        let expected = face_oracle(&halo, &[1, 2]);
        assert_eq!(emitted_unit_faces(&mesh), expected);
    }

    #[test]
    fn greedy_mesh_rebuilds_cavity_faces_without_leaking_internal_surfaces() {
        let mut halo = empty_halo();
        for y in 10..13 {
            for z in 4..7 {
                for x in 4..7 {
                    set_halo(&mut halo, x, y, z, 1);
                }
            }
        }
        set_halo(&mut halo, 5, 11, 5, 0);
        let defs = [MfRenderBlockInfo { id: 1, flags: 1, tile_top: 7, tile_side: 8, tile_bottom: 9 }];
        let mesh = build_opaque_chunk_mesh(&halo, &defs, 0, 0);
        let expected = face_oracle(&halo, &[1]);
        assert_eq!(emitted_unit_faces(&mesh), expected);
        assert_eq!(expected.len(), 60, "3x3x3 shell with a one-block cavity exposes 60 unit faces");
    }

    #[test]
    fn mesh_revision_guard_accepts_unchanged_source_and_halo() {
        let revisions = [7u64, 2, 3, 4, 5];
        assert!(mesh_revisions_match(&revisions, &revisions));
    }

    #[test]
    fn mesh_revision_guard_rejects_source_or_any_neighbor_edit() {
        let captured = [7u64, 2, 3, 4, 5];
        for changed in 0..5 {
            let mut current = captured;
            current[changed] += 1;
            assert!(!mesh_revisions_match(&captured, &current));
        }
    }

    #[test]
    fn mesh_revision_guard_rejects_missing_neighbor_revision() {
        let captured = [7u64, 2, 3, 4, 5];
        let mut current = captured;
        current[3] = 0;
        assert!(!mesh_revisions_match(&captured, &current));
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

    #[test]
    fn render_ffi_rejects_null_and_wrong_sized_inputs_without_mutating_output() {
        let mut output = MfRenderMeshBuffer::default();
        let status = unsafe {
            minefade_render_build_opaque_mesh(
                core::ptr::null(), 0, core::ptr::null(), 0, 0, 0, &mut output,
            )
        };
        assert_eq!(status, 0);
        assert!(output.vertices.is_null());
        assert_eq!(output.length, 0);
        assert_eq!(output.capacity, 0);

        let halo = empty_halo();
        let status = unsafe {
            minefade_render_build_opaque_mesh(
                halo.as_ptr(), halo.len() - 1, core::ptr::null(), 0, 0, 0, &mut output,
            )
        };
        assert_eq!(status, 0);
        assert!(output.vertices.is_null());
    }

    #[test]
    fn render_ffi_mesh_buffer_ownership_can_be_released_twice_safely() {
        let halo = empty_halo();
        let mut output = MfRenderMeshBuffer::default();
        let status = unsafe {
            minefade_render_build_opaque_mesh(
                halo.as_ptr(), halo.len(), core::ptr::null(), 0, 0, 0, &mut output,
            )
        };
        assert_eq!(status, 1);
        unsafe { minefade_render_free_mesh(&mut output); }
        assert!(output.vertices.is_null());
        assert_eq!(output.length, 0);
        assert_eq!(output.capacity, 0);

        // Free is deliberately idempotent after the buffer has been reset.
        unsafe { minefade_render_free_mesh(&mut output); }
        assert!(output.vertices.is_null());
    }

    #[test]
    fn render_ffi_returns_owned_mesh_and_resets_buffer_after_free() {
        let mut halo = empty_halo();
        set_halo(&mut halo, 0, 0, 0, 1);
        let definitions = [MfRenderBlockInfo {
            id: 1, flags: 1, tile_top: 7, tile_side: 8, tile_bottom: 9,
        }];
        let mut output = MfRenderMeshBuffer::default();
        let status = unsafe {
            minefade_render_build_opaque_mesh(
                halo.as_ptr(), halo.len(), definitions.as_ptr(), definitions.len(),
                -2, 3, &mut output,
            )
        };
        assert_eq!(status, 1);
        assert_eq!(output.length, 36);
        assert!(!output.vertices.is_null());
        assert!(output.capacity >= output.length);

        unsafe { minefade_render_free_mesh(&mut output); }
        assert!(output.vertices.is_null());
        assert_eq!(output.length, 0);
        assert_eq!(output.capacity, 0);
    }

    #[test]
    fn render_ffi_free_accepts_null_buffer_pointer() {
        unsafe { minefade_render_free_mesh(core::ptr::null_mut()); }
    }
}
