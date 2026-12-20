#ifndef MINEFADE_CORE_H
#define MINEFADE_CORE_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MINEFADE_CORE_ABI_VERSION 5u

typedef struct MfPlayerState {
    float x, y, z;
    float yaw, pitch;
    float vertical_velocity;
    float movement_x, movement_y;
    float walk_phase;
    float animation_time;
    uint8_t grounded;
    uint8_t reserved[3];
} MfPlayerState;

typedef struct MfPlayerPose {
    float left_arm_pitch;
    float right_arm_pitch;
    float left_leg_pitch;
    float right_leg_pitch;
    float torso_bob;
    float torso_pitch;
    float head_yaw;
    float head_pitch;
    float eyelid;
    float jump_amount;
} MfPlayerPose;

typedef struct MfPlayerActionState {
    uint8_t kind;
    uint8_t flags;
    uint8_t reserved[2];
    float amount;
    float death_progress;
    float fall_amount;
    float landing_amount;
} MfPlayerActionState;

typedef struct MfPlayerPoseV2 {
    MfPlayerPose base;
    float torso_roll;
    float left_arm_roll;
    float right_arm_roll;
    float weapon_pitch;
    float hit_window;
    float foot_lift;
    float crouch_amount;
    float sprint_amount;
} MfPlayerPoseV2;

typedef struct MfEntityState {
    float x, y, z;
    float phase;
    float speed;
    int32_t kind;
} MfEntityState;

typedef struct MfEntityPose {
    float front_left_leg_pitch;
    float front_right_leg_pitch;
    float rear_left_leg_pitch;
    float rear_right_leg_pitch;
    float body_bob;
    float head_pitch;
    float head_yaw;
    float tail_yaw;
    float left_wing_roll;
    float right_wing_roll;
    float eyelid;
} MfEntityPose;

typedef struct MfEnvironmentState {
    float time_of_day;
    float daylight;
} MfEnvironmentState;

#define MINEFADE_TERRAIN_CHUNK_SIZE 16u
#define MINEFADE_TERRAIN_WORLD_HEIGHT 96u
#define MINEFADE_TERRAIN_COLUMN_COUNT 256u

typedef struct MfTerrainColumn {
    uint8_t biome;
    uint8_t reserved[3];
    int32_t height;
    float temperature;
    float humidity;
} MfTerrainColumn;

typedef struct MfTerrainNoiseColumn {
    float cave_a[MINEFADE_TERRAIN_WORLD_HEIGHT];
    float cave_b[MINEFADE_TERRAIN_WORLD_HEIGHT];
    float cavern[MINEFADE_TERRAIN_WORLD_HEIGHT];
    float ore[MINEFADE_TERRAIN_WORLD_HEIGHT];
    float cave_climate;
} MfTerrainNoiseColumn;

typedef struct MfTerrainStructureDefinition {
    uint32_t structure_hash;
    float chance;
    uint32_t first_block;
    uint32_t block_count;
    uint8_t replace_existing;
    uint8_t reserved[3];
} MfTerrainStructureDefinition;

typedef struct MfTerrainStructureBlock {
    int16_t x;
    int16_t y;
    int16_t z;
    uint16_t block_id;
} MfTerrainStructureBlock;

typedef struct MfRenderBlockInfo {
    uint16_t id;
    uint16_t flags;
    uint16_t tile_top;
    uint16_t tile_side;
    uint16_t tile_bottom;
} MfRenderBlockInfo;

typedef struct MfRenderVertex {
    float x, y, z;
    float nx, ny, nz;
    float r, g, b;
    float u, v, atlas_tile;
} MfRenderVertex;

typedef struct MfRenderMeshBuffer {
    MfRenderVertex* vertices;
    size_t length;
    size_t capacity;
} MfRenderMeshBuffer;

uint8_t minefade_terrain_sample_column(
    uint32_t seed, int32_t world_x, int32_t world_z,
    uint32_t generation_version, uint8_t flat_world, MfTerrainColumn* output);
uint8_t minefade_terrain_generate_chunk(
    uint32_t seed, int32_t chunk_x, int32_t chunk_z,
    uint32_t generation_version, uint8_t flat_world,
    MfTerrainColumn* columns, uint32_t column_capacity,
    MfTerrainNoiseColumn* noise_columns, uint32_t noise_capacity);

uint8_t minefade_terrain_build_chunk(
    uint32_t seed, int32_t chunk_x, int32_t chunk_z, uint32_t generation_version,
    const MfTerrainColumn* columns, uint32_t column_capacity,
    const MfTerrainNoiseColumn* noise_columns, uint32_t noise_capacity,
    const uint16_t* custom_surface_blocks, const uint16_t* custom_filler_blocks,
    uint32_t custom_capacity, uint16_t* output_blocks, uint32_t output_capacity);

uint8_t minefade_terrain_place_vegetation(
    uint32_t seed, int32_t chunk_x, int32_t chunk_z,
    const MfTerrainColumn* columns, uint32_t column_capacity,
    uint16_t* output_blocks, uint32_t output_capacity);

uint8_t minefade_terrain_place_structures(
    uint32_t seed, int32_t chunk_x, int32_t chunk_z,
    const MfTerrainColumn* columns, uint32_t column_capacity,
    const MfTerrainStructureDefinition* structures, uint32_t structure_count,
    const MfTerrainStructureBlock* structure_blocks, uint32_t structure_block_count,
    uint16_t* output_blocks, uint32_t output_capacity, uint8_t generate_structures);

typedef struct MfDroppedItemState {
    float x, y, z;
    float velocity_x, velocity_y, velocity_z;
    float age;
} MfDroppedItemState;

typedef uint8_t (*MfIsSolidCallback)(int32_t x, int32_t y, int32_t z, void* user_data);
typedef int32_t (*MfSurfaceHeightCallback)(int32_t x, int32_t z, void* user_data);

uint32_t minefade_core_abi_version(void);
float minefade_combat_mitigate_damage(float raw_damage, uint32_t mod_armor_protection, uint32_t equipped_pieces);
/* Bounded Rust A*: start is the centre of a 5x5 grid; mask bits are row-major. */
uint8_t minefade_navigation_find_step(int32_t goal_x, int32_t goal_z, uint32_t blocked_mask, int32_t* step_x, int32_t* step_z);

/* Rust-owned stale mesh guard: compares chunk + four horizontal neighbor revisions. */
uint8_t minefade_render_mesh_revisions_match(const uint64_t* captured_5, const uint64_t* current_5);
/* Rust-owned conservative chunk frustum visibility. */
uint8_t minefade_render_aabb_visible(const float* bounds_minmax, const float* frustum_planes_6x4, uint8_t frustum_valid, float margin);
/* Rust-owned greedy meshing for full opaque cubes. Halo layout is 18x96x18. */
uint8_t minefade_render_build_opaque_mesh(
    const uint16_t* halo, size_t halo_length,
    const MfRenderBlockInfo* definitions, size_t definition_count,
    int32_t chunk_x, int32_t chunk_z, MfRenderMeshBuffer* output);
void minefade_render_free_mesh(MfRenderMeshBuffer* output);

/* Rust-owned LAN packet validation and interpolation. */
uint8_t minefade_lan_validate_state(int32_t id, float x, float y, float z, float yaw, float move_x, float move_y);
uint8_t minefade_lan_validate_block(int32_t x, int32_t y, int32_t z, int32_t block_id);
void minefade_lan_interpolate(const float* a, const float* b, float alpha, float* output);

/* MFMod v1 validation: 0 valid, 1 invalid package, 2 invalid arguments. */
uint32_t minefade_mod_validate_v1(
    const uint8_t* data, size_t length, uint8_t* error_buffer, size_t error_capacity);
/* Validates and transactionally extracts MFMod v1 into the mods root. */
uint32_t minefade_mod_install_v1(
    const uint8_t* data, size_t length,
    const uint8_t* mods_root, size_t mods_root_length,
    uint8_t* error_buffer, size_t error_capacity);
/* Revalidates every installed MFMod v1 file against manifest size/SHA-256. */
uint32_t minefade_mod_verify_installed_v1(
    const uint8_t* root, size_t root_length, uint8_t* output, size_t output_capacity);
/* Revalidates every installed legacy MFMod v3 file against manifest size/SHA-256. */
uint32_t minefade_mod_verify_installed_v3(
    const uint8_t* root, size_t root_length,
    const uint8_t* engine_version, size_t engine_version_length,
    uint8_t* output, size_t output_capacity);
/* Writes a JSON array of MFMod IDs in deterministic dependency order. */
uint32_t minefade_mod_resolve_v1(
    const uint8_t* input, size_t input_length, uint8_t* output, size_t output_capacity);
uint32_t minefade_mod_validate_content_v1(
    const uint8_t* mod_id, size_t mod_id_length,
    const uint8_t* input, size_t input_length,
    uint8_t* output, size_t output_capacity);
uint8_t minefade_mod_has_dependency_v1(
    const uint8_t* input, size_t input_length,
    const uint8_t* candidate_id, size_t candidate_length,
    const uint8_t* dependency_id, size_t dependency_length);

#define MINEFADE_INVENTORY_SLOT_COUNT 36u

uint8_t minefade_inventory_can_add(
    const uint32_t* counts, uint32_t slot_count,
    uint16_t item_id, uint16_t amount, uint16_t stack_limit);
uint8_t minefade_inventory_add(
    uint32_t* counts, uint32_t slot_count,
    uint16_t item_id, uint16_t amount, uint16_t stack_limit);
void minefade_dropped_item_update(
    MfDroppedItemState* state,
    float delta_seconds,
    MfIsSolidCallback is_solid,
    void* user_data);
/* Deterministic single-cell fluid step. IDs retain the existing MFVOX catalog. */
uint8_t minefade_fluid_next_cell(
    uint16_t center, uint16_t above, uint8_t below_solid,
    uint16_t north, uint16_t east, uint16_t south, uint16_t west,
    uint16_t* output);

uint8_t minefade_inventory_move_or_merge(
    uint32_t* counts, uint16_t* durability, uint32_t slot_count,
    uint32_t source, uint32_t destination, uint16_t stack_limit,
    uint8_t source_durable, uint8_t destination_durable);
uint8_t minefade_inventory_split_stack(
    uint32_t* counts, uint16_t* durability, uint32_t slot_count,
    uint32_t source, uint32_t destination, uint16_t stack_limit,
    uint8_t source_durable);

uint16_t minefade_inventory_selected_item_id(
    const uint32_t* counts, uint32_t slot_count, uint32_t selected_slot);
uint8_t minefade_inventory_consume_selected(
    uint32_t* counts, uint32_t slot_count, uint32_t selected_slot, uint16_t amount);

void minefade_player_set_movement(MfPlayerState* state, float x, float y);
void minefade_player_rotate(MfPlayerState* state, float delta_x, float delta_y);
void minefade_player_jump(MfPlayerState* state);
void minefade_player_swim_up(MfPlayerState* state, uint8_t fluid_kind);
void minefade_player_update(
    MfPlayerState* state,
    float delta_seconds,
    uint8_t in_fluid,
    MfIsSolidCallback is_solid,
    void* user_data);
void minefade_player_apply_fluid_pose(uint8_t fluid_kind, float animation_phase, MfPlayerPose* output);
void minefade_player_compute_pose(
    const MfPlayerState* state,
    uint8_t animation_quality,
    uint8_t animations_enabled,
    MfPlayerPose* output);
void minefade_player_compute_pose_v2(
    const MfPlayerState* state,
    const MfPlayerActionState* actions,
    uint8_t animation_quality,
    uint8_t animations_enabled,
    uint8_t fluid_kind,
    float animation_phase,
    MfPlayerPoseV2* output);

void minefade_entity_update(
    MfEntityState* state,
    float delta_seconds,
    MfIsSolidCallback is_solid,
    MfSurfaceHeightCallback surface_height,
    void* user_data);
void minefade_entity_compute_pose(
    int32_t kind,
    float phase,
    float animation_time,
    uint8_t behavior,
    uint8_t animation_quality,
    uint8_t animations_enabled,
    MfEntityPose* output);

void minefade_environment_update(MfEnvironmentState* state, float delta_seconds);
void minefade_environment_sky_color(const MfEnvironmentState* state, float output_rgb[3]);
void minefade_environment_sun_direction(const MfEnvironmentState* state, float output_xyz[3]);

#ifdef __cplusplus
}
#endif

#endif /* MINEFADE_CORE_H */
