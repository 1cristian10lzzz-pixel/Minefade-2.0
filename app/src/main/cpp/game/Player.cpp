#include "Player.h"
#include "EquipmentAttachmentSystem.h"
#include "minefade_core.h"

static_assert(minefade::Inventory::kSlotCount == MINEFADE_INVENTORY_SLOT_COUNT,
              "C++ inventory slot count differs from the Rust ABI");
static_assert(sizeof(MfDroppedItemState) == 28u, "Rust/C dropped-item ABI mismatch");

static_assert(sizeof(MfPlayerState) == 44u, "Rust/C player state ABI mismatch");
static_assert(sizeof(MfPlayerPose) == 40u, "Rust/C player pose ABI mismatch");
static_assert(sizeof(MfPlayerActionState) == 20u, "Rust/C player action ABI mismatch");
static_assert(sizeof(MfPlayerPoseV2) == 72u, "Rust/C player pose v2 ABI mismatch");
static_assert(sizeof(MfEntityState) == 24u, "Rust/C entity state ABI mismatch");
static_assert(sizeof(MfEntityPose) == 44u, "Rust/C entity pose ABI mismatch");
static_assert(sizeof(MfEnvironmentState) == 8u, "Rust/C environment ABI mismatch");

#include <algorithm>
#include <cmath>
#include <string_view>

namespace minefade {
namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr std::array<std::array<float,3>,6> kPlayerSkinPalette{{
    {{0.91f,0.75f,0.61f}},{{0.75f,0.51f,0.37f}},{{0.58f,0.36f,0.25f}},
    {{0.95f,0.80f,0.68f}},{{0.68f,0.43f,0.31f}},{{0.43f,0.28f,0.21f}}
}};
constexpr std::array<std::array<float,3>,6> kPlayerOutfitPalette{{
    {{0.18f,0.55f,0.39f}},{{0.25f,0.41f,0.76f}},{{0.66f,0.35f,0.54f}},
    {{0.70f,0.47f,0.19f}},{{0.34f,0.42f,0.50f}},{{0.27f,0.48f,0.36f}}
}};
constexpr std::array<std::array<float,3>,6> kPlayerArmourPalette{{
    {{0.0f,0.0f,0.0f}},{{0.48f,0.34f,0.24f}},{{0.61f,0.69f,0.74f}},
    {{0.26f,0.52f,0.66f}},{{0.61f,0.46f,0.78f}},{{0.82f,0.88f,0.91f}}
}};
int FloorToInt(float value) { return static_cast<int>(std::floor(value)); }

std::uint16_t MaxToolDurability(const BlockDefinition* definition) {
    if (definition == nullptr) return 0u;
    if (definition->durability > 0u &&
        (definition->attackDamage > 0.0f || definition->preferredTool != BlockTool::None))
        return definition->durability;
    const std::string_view key(definition->key);
    if (key.find("_pickaxe") == std::string_view::npos &&
        key.find("_axe") == std::string_view::npos &&
        key.find("_shovel") == std::string_view::npos &&
        key.find("_sword") == std::string_view::npos &&
        key.find("_hoe") == std::string_view::npos) return 0u;
    if (key.find("_wooden_") != std::string_view::npos) return 60u;
    if (key.find("_stone_") != std::string_view::npos) return 132u;
    if (key.find("_copper_") != std::string_view::npos) return 181u;
    if (key.find("_iron_") != std::string_view::npos) return 251u;
    if (key.find("_gold_") != std::string_view::npos) return 33u;
    if (key.find("_diamond_") != std::string_view::npos) return 1562u;
    if (key.find("_emerald_") != std::string_view::npos) return 1900u;
    return 60u;
}

Vec3 CrossPlayer(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

Vec3 PlayerLocalPoint(const Vec3& anchor, float yaw, float x, float y, float z) {
    // Rotate the model's positive local-Z front onto Player::Forward while
    // retaining a right-handed basis for OpenGL back-face culling.
    const Vec3 right{std::sin(yaw), 0.0f, -std::cos(yaw)};
    const Vec3 forward{std::cos(yaw), 0.0f, std::sin(yaw)};
    return {
        anchor.x + right.x * x + forward.x * z,
        anchor.y + y,
        anchor.z + right.z * x + forward.z * z
    };
}

void AppendContactShadow(std::vector<WorldVertex>& output,const Vec3& position,
                          float radiusX,float radiusZ,float opacity) {
    constexpr int segments=18;
    const float y=position.y+0.018f;
    const std::array<float,3> inner{0.10f*opacity,0.12f*opacity,0.15f*opacity};
    const std::array<float,3> outer{0.19f*opacity,0.22f*opacity,0.25f*opacity};
    for(int segment=0;segment<segments;++segment) {
        const float a0=2.0f*kPi*static_cast<float>(segment)/static_cast<float>(segments);
        const float a1=2.0f*kPi*static_cast<float>(segment+1)/static_cast<float>(segments);
        const Vec3 center{position.x,y,position.z};
        const Vec3 p0{position.x+std::cos(a0)*radiusX,y,position.z+std::sin(a0)*radiusZ};
        const Vec3 p1{position.x+std::cos(a1)*radiusX,y,position.z+std::sin(a1)*radiusZ};
        output.push_back({center.x,center.y,center.z,0,1,0,inner[0],inner[1],inner[2],0.5f,0.5f});
        output.push_back({p1.x,p1.y,p1.z,0,1,0,outer[0],outer[1],outer[2],0.5f,0.5f});
        output.push_back({p0.x,p0.y,p0.z,0,1,0,outer[0],outer[1],outer[2],0.5f,0.5f});
    }
}

void AppendPlayerBoxAnimated(std::vector<WorldVertex>& output, const Vec3& anchor, float yaw,
                             const Vec3& localCenter, const Vec3& half,
                             const std::array<float, 3>& color,
                             const Vec3& pivot, const Vec3& rotation) {
    static constexpr std::array<std::array<std::array<float, 3>, 4>, 6> faces{{
        {{{{1,0,0}},{{1,1,0}},{{1,1,1}},{{1,0,1}}}},
        {{{{0,0,1}},{{0,1,1}},{{0,1,0}},{{0,0,0}}}},
        {{{{0,1,1}},{{1,1,1}},{{1,1,0}},{{0,1,0}}}},
        {{{{0,0,0}},{{1,0,0}},{{1,0,1}},{{0,0,1}}}},
        {{{{1,0,1}},{{1,1,1}},{{0,1,1}},{{0,0,1}}}},
        {{{{0,0,0}},{{0,1,0}},{{1,1,0}},{{1,0,0}}}}
    }};
    static constexpr std::array<float, 6> shade{{0.84f, 0.84f, 1.0f, 0.56f, 0.91f, 0.91f}};
    static constexpr std::array<int, 6> order{{0, 1, 2, 0, 2, 3}};
    const float cx = std::cos(rotation.x), sx = std::sin(rotation.x);
    const float cy = std::cos(rotation.y), sy = std::sin(rotation.y);
    const float cz = std::cos(rotation.z), sz = std::sin(rotation.z);
    const auto transform = [&](float x, float y, float z) {
        x -= pivot.x; y -= pivot.y; z -= pivot.z;
        const float y1 = y * cx - z * sx;
        const float z1 = y * sx + z * cx;
        const float x2 = x * cy + z1 * sy;
        const float z2 = -x * sy + z1 * cy;
        const float x3 = x2 * cz - y1 * sz;
        const float y3 = x2 * sz + y1 * cz;
        return PlayerLocalPoint(anchor, yaw, pivot.x + x3, pivot.y + y3, pivot.z + z2);
    };
    for (std::size_t face = 0; face < faces.size(); ++face) {
        std::array<Vec3, 4> points{};
        for (std::size_t i = 0; i < points.size(); ++i) {
            const auto& p = faces[face][i];
            const float lx = localCenter.x + (p[0] * 2.0f - 1.0f) * half.x;
            const float ly = localCenter.y + (p[1] * 2.0f - 1.0f) * half.y;
            const float lz = localCenter.z + (p[2] * 2.0f - 1.0f) * half.z;
            points[i] = transform(lx, ly, lz);
        }
        const Vec3 edgeA{points[1].x - points[0].x, points[1].y - points[0].y, points[1].z - points[0].z};
        const Vec3 edgeB{points[2].x - points[0].x, points[2].y - points[0].y, points[2].z - points[0].z};
        Vec3 normal = CrossPlayer(edgeA, edgeB);
        const float length = std::sqrt(std::max(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z, 0.000001f));
        normal = {normal.x / length, normal.y / length, normal.z / length};
        for (int index : order) {
            const Vec3& p = points[static_cast<std::size_t>(index)];
            const float light = shade[face];
            output.push_back({p.x, p.y, p.z, normal.x, normal.y, normal.z,
                              color[0] * light, color[1] * light, color[2] * light, 0.5f, 0.5f});
        }
    }
}

void AppendPlayerBox(std::vector<WorldVertex>& output, const Vec3& anchor, float yaw,
                     const Vec3& localCenter, const Vec3& half,
                     const std::array<float, 3>& color) {
    AppendPlayerBoxAnimated(output, anchor, yaw, localCenter, half, color,
                            localCenter, {0.0f, 0.0f, 0.0f});
}

void AppendEntityBoxAnimated(std::vector<WorldVertex>& output, const Vec3& anchor,
                             const Vec3& centerOffset, const Vec3& half,
                             const std::array<float, 3>& color,
                             const Vec3& pivotOffset, const Vec3& rotation) {
    // A -90 degree basis maps the player-local right/back axes to world X/Z.
    AppendPlayerBoxAnimated(output, anchor, -kPi * 0.5f, centerOffset, half,
                            color, pivotOffset, rotation);
}

void AppendEntityBoxAnimatedFacing(std::vector<WorldVertex>& output, const Vec3& anchor, float yaw,
                                   const Vec3& centerOffset, const Vec3& half,
                                   const std::array<float, 3>& color,
                                   const Vec3& pivotOffset, const Vec3& rotation) {
    AppendPlayerBoxAnimated(output, anchor, yaw, centerOffset, half,
                            color, pivotOffset, rotation);
}

void UpdateEntityVerticalMotion(Entity& entity, const VoxelWorld& world, float dt) {
    const float targetY = static_cast<float>(world.GetSurfaceHeight(
        FloorToInt(entity.position.x), FloorToInt(entity.position.z))) + 1.0f;
    const float heightError = targetY - entity.position.y;

    // A one-block rise starts a short hop; a drop is handled by gravity.
    // Both paths share the same landing probe, avoiding visible Y teleports.
    if (entity.grounded) {
        if (heightError > 0.20f && heightError <= 1.20f) {
            entity.verticalVelocity = 6.5f;
            entity.grounded = false;
        } else if (heightError >= -0.06f && heightError <= 0.06f) {
            entity.position.y = targetY;
            entity.verticalVelocity = 0.0f;
            return;
        } else {
            entity.grounded = false;
            if (heightError < -0.06f) entity.verticalVelocity = 0.0f;
        }
    }

    constexpr float gravity = 18.0f;
    entity.verticalVelocity = std::max(-18.0f, entity.verticalVelocity - gravity * dt);
    const float nextY = entity.position.y + entity.verticalVelocity * dt;
    if (nextY <= targetY) {
        entity.position.y = targetY;
        entity.verticalVelocity = 0.0f;
        entity.grounded = true;
    } else {
        entity.position.y = nextY;
        entity.grounded = false;
    }
}

std::uint8_t WorldSolidForRust(std::int32_t x, std::int32_t y, std::int32_t z, void* userData) {
    const auto* world = static_cast<const VoxelWorld*>(userData);
    return world != nullptr && world->IsSolid(x, y, z) ? 1u : 0u;
}

std::int32_t WorldSurfaceForRust(std::int32_t x, std::int32_t z, void* userData) {
    const auto* world = static_cast<const VoxelWorld*>(userData);
    return world != nullptr ? world->GetSurfaceHeight(x, z) : 0;
}

MfPlayerState ToRustPlayerState(const Player& player) {
    MfPlayerState state{};
    state.x = player.position.x; state.y = player.position.y; state.z = player.position.z;
    state.yaw = player.yaw; state.pitch = player.pitch;
    state.vertical_velocity = player.verticalVelocity;
    state.movement_x = player.movementX; state.movement_y = player.movementY;
    state.walk_phase = player.walkPhase; state.animation_time = player.animationTime;
    state.grounded = player.grounded ? 1u : 0u;
    return state;
}

void ApplyRustPlayerState(Player& player, const MfPlayerState& state) {
    player.position = {state.x, state.y, state.z};
    player.yaw = state.yaw; player.pitch = state.pitch;
    player.verticalVelocity = state.vertical_velocity;
    player.movementX = state.movement_x; player.movementY = state.movement_y;
    player.walkPhase = state.walk_phase; player.animationTime = state.animation_time;
    player.grounded = state.grounded != 0;
}
}

Vec3 Player::Forward() const {
    const float cp = std::cos(pitch);
    return {std::cos(yaw) * cp, std::sin(pitch), std::sin(yaw) * cp};
}

Vec3 Player::CameraPosition() const { return {position.x, position.y + (crouching ? 1.32f : 1.58f), position.z}; }

void Player::SetMovement(float x, float y) {
    MfPlayerState state = ToRustPlayerState(*this);
    minefade_player_set_movement(&state, x, y);
    ApplyRustPlayerState(*this, state);
}

void Player::Rotate(float deltaX, float deltaY) {
    MfPlayerState state = ToRustPlayerState(*this);
    minefade_player_rotate(&state, deltaX, deltaY);
    ApplyRustPlayerState(*this, state);
}

void Player::Jump() {
    MfPlayerState state = ToRustPlayerState(*this);
    if (fluidState != 0u) {
        minefade_player_swim_up(&state, fluidState);
    } else {
        minefade_player_jump(&state);
        state.vertical_velocity *= std::clamp(jumpMultiplier, 0.75f, 1.5f);
    }
    ApplyRustPlayerState(*this, state);
}

void Player::SetJumpMultiplier(float multiplier) {
    jumpMultiplier = std::clamp(multiplier, 0.75f, 1.5f);
}

void Player::SetAnimationOptions(std::uint8_t quality, bool enabled) {
    animationQuality = std::min<std::uint8_t>(quality, 2u);
    animationsEnabled = enabled;
}

void Player::SetAppearance(const std::array<int, 6>& values) {
    for (std::size_t i = 0; i < appearance.size(); ++i)
        appearance[i] = std::clamp(values[i], 0, 5);
}

std::array<float, 3> Player::FirstPersonSkinColor() const {
    return kPlayerSkinPalette[static_cast<std::size_t>(std::clamp(appearance[0], 0, 5))];
}

std::array<float, 3> Player::FirstPersonSleeveColor() const {
    return kPlayerOutfitPalette[static_cast<std::size_t>(std::clamp(appearance[3], 0, 5))];
}

bool Player::ResolveSafeSpawn(const VoxelWorld& world) {
    constexpr float bodyRadius = 0.29f;
    constexpr float bodyHeight = 1.80f;
    const auto clearAt = [&world](float x, float y, float z) {
        const int minX = FloorToInt(x - bodyRadius);
        const int maxX = FloorToInt(x + bodyRadius);
        const int minZ = FloorToInt(z - bodyRadius);
        const int maxZ = FloorToInt(z + bodyRadius);
        const int minY = FloorToInt(y + 0.06f);
        const int maxY = FloorToInt(y + bodyHeight - 0.06f);
        for (int by = minY; by <= maxY; ++by)
            for (int bz = minZ; bz <= maxZ; ++bz)
                for (int bx = minX; bx <= maxX; ++bx)
                    if (world.IsSolid(bx, by, bz)) return false;
        return true;
    };

    if (std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(position.z) &&
        position.y >= 1.0f && position.y <= static_cast<float>(VoxelWorld::kWorldHeight - 2) &&
        clearAt(position.x, position.y, position.z)) {
        return true;
    }

    const int originX = std::isfinite(position.x) ? FloorToInt(position.x) : 8;
    const int originZ = std::isfinite(position.z) ? FloorToInt(position.z) : 8;
    // Search outward from the saved position first, so recovery is minimally disruptive.
    for (int radius = 0; radius <= 12; ++radius) {
        for (int dz = -radius; dz <= radius; ++dz) {
            for (int dx = -radius; dx <= radius; ++dx) {
                if (std::max(std::abs(dx), std::abs(dz)) != radius) continue;
                const int x = originX + dx;
                const int z = originZ + dz;
                const int surface = world.GetSurfaceHeight(x, z);
                const float candidateX = static_cast<float>(x) + 0.5f;
                const float candidateY = static_cast<float>(surface) + 1.001f;
                const float candidateZ = static_cast<float>(z) + 0.5f;
                if (surface <= 0 || candidateY >= static_cast<float>(VoxelWorld::kWorldHeight - 2) ||
                    !clearAt(candidateX, candidateY, candidateZ)) {
                    continue;
                }
                position = {candidateX, candidateY, candidateZ};
                verticalVelocity = 0.0f;
                movementX = movementY = 0.0f;
                grounded = false;
                return true;
            }
        }
    }
    return false;
}

float Player::AttackHitWindow() const {
    if (actionKind != 1u || actionAmount <= 0.0f) return 0.0f;
    const MfPlayerState state = ToRustPlayerState(*this);
    MfPlayerActionState actions{};
    actions.kind = actionKind;
    actions.flags = static_cast<std::uint8_t>(
        ((speedMultiplier >= 1.22f && !crouching) ? 1u : 0u) | (crouching ? 2u : 0u));
    actions.amount = actionAmount;
    actions.death_progress = deathProgress;
    actions.fall_amount = (!grounded && verticalVelocity < 0.0f)
        ? std::clamp(-verticalVelocity / 7.2f, 0.0f, 1.0f) : 0.0f;
    actions.landing_amount = landingAmount;
    MfPlayerPoseV2 pose{};
    // Combat timing remains authoritative when visual animation rendering is disabled.
    minefade_player_compute_pose_v2(&state, &actions, animationQuality, 1u,
        fluidState, walkPhase + animationTime, &pose);
    return std::isfinite(pose.hit_window)
        ? std::clamp(pose.hit_window, 0.0f, 1.0f) : 0.0f;
}

void Player::AppendMesh(std::vector<WorldVertex>& output, const Inventory* inventory) const {
    const Vec3 anchor = position;
    if(contactShadows)
        AppendContactShadow(output,{anchor.x,anchor.y-0.98f,anchor.z},0.48f,0.34f,1.0f);
    const MfPlayerState state = ToRustPlayerState(*this);
    MfPlayerActionState actions{};
    actions.kind = actionKind;
    actions.flags = static_cast<std::uint8_t>(
        ((speedMultiplier >= 1.22f && !crouching) ? 1u : 0u) | (crouching ? 2u : 0u));
    actions.amount = actionAmount;
    actions.death_progress = deathProgress;
    actions.fall_amount = (!grounded && verticalVelocity < 0.0f)
        ? std::clamp(-verticalVelocity / 7.2f, 0.0f, 1.0f) : 0.0f;
    actions.landing_amount = landingAmount;
    MfPlayerPoseV2 animated{};
    minefade_player_compute_pose_v2(&state, &actions, animationQuality,
        animationsEnabled ? 1u : 0u, fluidState, walkPhase + animationTime, &animated);
    MfPlayerPose& pose = animated.base;
    const float stride = pose.left_leg_pitch * 0.45f;
    // Original Minefade adventurer silhouette: boots, trousers, tunic, arms, hands,
    // face and hair. Every part is transformed by the player's yaw, not world axes.
    static constexpr std::array<std::array<float,3>,6> hairPalette{{
        {{0.48f,0.29f,0.17f}},{{0.19f,0.16f,0.18f}},{{0.72f,0.50f,0.24f}},
        {{0.25f,0.39f,0.50f}},{{0.42f,0.30f,0.23f}},{{0.78f,0.70f,0.55f}}
    }};
    EquipmentVisualProfile helmetProfile, chestProfile, legProfile, bootProfile;
    const bool hasHelmet = EquipmentRegistry::ResolveArmor(inventory, 0u, helmetProfile);
    const bool hasChestplate = EquipmentRegistry::ResolveArmor(inventory, 1u, chestProfile);
    const bool hasLeggings = EquipmentRegistry::ResolveArmor(inventory, 2u, legProfile);
    const bool hasBoots = EquipmentRegistry::ResolveArmor(inventory, 3u, bootProfile);
    const auto& skin=kPlayerSkinPalette[static_cast<std::size_t>(appearance[0])];
    const auto& hair=hairPalette[static_cast<std::size_t>(appearance[1])];
    const auto& tunic=kPlayerOutfitPalette[static_cast<std::size_t>(appearance[3])];
    const auto& armour=kPlayerArmourPalette[static_cast<std::size_t>(appearance[4])];
    const int hairstyle=appearance[1];
    const int accessory=appearance[5];
    const std::array<float, 3> trim{{0.88f, 0.66f, 0.28f}};
    const std::array<float, 3> trousers{{0.19f, 0.25f, 0.43f}};
    const std::array<float, 3> boots{{0.25f, 0.16f, 0.11f}};

    if (!hasChestplate) {
        AppendPlayerBoxAnimated(output, anchor, yaw,
            {0.0f, 1.08f + pose.torso_bob, 0.0f}, {0.32f, 0.40f, 0.19f}, tunic,
            {0.0f, 1.08f, 0.0f}, {pose.torso_pitch, 0.0f, animated.torso_roll});
        AppendPlayerBoxAnimated(output, anchor, yaw,
            {0.0f, 1.37f + pose.torso_bob, 0.0f}, {0.33f, 0.10f, 0.195f}, trim,
            {0.0f, 1.37f, 0.0f}, {pose.torso_pitch * 0.6f, 0.0f, animated.torso_roll * 0.6f});
    }

    const float torsoOffset = pose.torso_bob;
    if (!hasChestplate) {
        AppendPlayerBoxAnimated(output,anchor,yaw,{-0.43f,1.08f+torsoOffset,0.0f},{0.145f,0.34f,0.145f},tunic,
            {-0.43f,1.38f,0.0f},{pose.left_arm_pitch,animated.left_arm_roll,0.0f});
        AppendPlayerBoxAnimated(output,anchor,yaw,{0.43f,1.08f+torsoOffset,0.0f},{0.145f,0.34f,0.145f},tunic,
            {0.43f,1.38f,0.0f},{pose.right_arm_pitch,animated.right_arm_roll,0.0f});
    }
    const Vec3 leftArmPivot = AttachmentSystem::LeftArmPivot();
    const Vec3 rightArmPivot = AttachmentSystem::RightArmPivot();
    // Hands share the upper-arm pivots, keeping tool grips aligned during animation.
    AppendPlayerBoxAnimated(output,anchor,yaw,{-0.43f,0.68f+torsoOffset,0.0f},
        {0.135f,0.12f,0.14f},skin,leftArmPivot,{pose.left_arm_pitch,animated.left_arm_roll,0.0f});
    AppendPlayerBoxAnimated(output,anchor,yaw,{0.43f,0.68f+torsoOffset,0.0f},
        {0.135f,0.12f,0.14f},skin,rightArmPivot,{pose.right_arm_pitch,animated.right_arm_roll,0.0f});

    if (!hasLeggings) {
        AppendPlayerBoxAnimated(output,anchor,yaw,{-0.17f,0.43f+stride,0.0f},{0.16f,0.37f,0.16f},trousers,
            {-0.17f,0.80f,0.0f},{pose.left_leg_pitch,0.0f,0.0f});
        AppendPlayerBoxAnimated(output,anchor,yaw,{0.17f,0.43f-stride,0.0f},{0.16f,0.37f,0.16f},trousers,
            {0.17f,0.80f,0.0f},{pose.right_leg_pitch,0.0f,0.0f});
    }
    if (!hasBoots) {
        AppendPlayerBoxAnimated(output,anchor,yaw,{-0.17f,0.105f+stride,0.025f},{0.165f,0.105f,0.205f},boots,
            {-0.17f,0.80f,0.0f},{pose.left_leg_pitch,0.0f,0.0f});
        AppendPlayerBoxAnimated(output,anchor,yaw,{0.17f,0.105f-stride,0.025f},{0.165f,0.105f,0.205f},boots,
            {0.17f,0.80f,0.0f},{pose.right_leg_pitch,0.0f,0.0f});
    }

    AppendPlayerBoxAnimated(output,anchor,yaw,{0.0f,1.63f+pose.torso_bob,0.015f},{0.25f,0.25f,0.245f},skin,
        {0.0f,1.63f,0.015f},{pose.head_pitch,pose.head_yaw,0.0f});
    if (!hasHelmet) {
        AppendPlayerBoxAnimated(output,anchor,yaw,{0.0f,1.83f+pose.torso_bob,-0.015f},{0.255f,0.075f,0.255f},hair,
            {0.0f,1.63f,0.015f},{pose.head_pitch,pose.head_yaw,0.0f});
        AppendPlayerBoxAnimated(output,anchor,yaw,{0.0f,1.63f+pose.torso_bob,-0.225f},{0.255f,0.10f,0.045f},hair,
            {0.0f,1.63f,0.015f},{pose.head_pitch,pose.head_yaw,0.0f});
        // Hairstyle slots alter the actual native silhouette, not just the menu swatch.
        if(hairstyle==1||hairstyle==2) {
            AppendPlayerBox(output,anchor,yaw,{-0.19f,1.72f,0.19f},{0.10f,0.18f,0.12f},hair);
        } else if(hairstyle==3||hairstyle==4) {
            AppendPlayerBox(output,anchor,yaw,{0.23f,1.43f,-0.02f},{0.085f,0.34f,0.10f},hair);
        } else if(hairstyle==5) {
            AppendPlayerBox(output,anchor,yaw,{0.0f,1.99f,-0.015f},{0.11f,0.16f,0.12f},hair);
        }
    }

    // Skin/eye palettes, armour overlays and accessories are applied on the in-world avatar.
    static constexpr std::array<std::array<float,3>,6> eyePalette{{
        {{0.48f,0.34f,0.20f}},{{0.30f,0.62f,0.82f}},{{0.29f,0.67f,0.43f}},
        {{0.52f,0.60f,0.68f}},{{0.13f,0.15f,0.22f}},{{0.82f,0.62f,0.25f}}
    }};
    const auto& eye=eyePalette[static_cast<std::size_t>(appearance[2])];
    const std::array<float,3> belt{{0.11f,0.16f,0.21f}};
    const float eyeOpen = std::max(0.08f, 1.0f - pose.eyelid * 0.92f);
    AppendPlayerBoxAnimated(output,anchor,yaw,{-0.105f,1.66f+pose.torso_bob,0.245f},
        {0.035f,0.045f*eyeOpen,0.018f},eye,{0.0f,1.63f,0.015f},{pose.head_pitch,pose.head_yaw,0.0f});
    AppendPlayerBoxAnimated(output,anchor,yaw,{0.105f,1.66f+pose.torso_bob,0.245f},
        {0.035f,0.045f*eyeOpen,0.018f},eye,{0.0f,1.63f,0.015f},{pose.head_pitch,pose.head_yaw,0.0f});
    AppendPlayerBox(output, anchor, yaw, {0.0f,1.57f,0.252f},{0.045f,0.035f,0.018f},trim);
    AppendPlayerBox(output, anchor, yaw, {0.0f,0.77f,0.0f},{0.325f,0.055f,0.198f},belt);
    AppendPlayerBox(output, anchor, yaw, {-0.22f,1.32f,0.0f},{0.13f,0.08f,0.205f},trim);
    AppendPlayerBox(output, anchor, yaw, {0.22f,1.32f,0.0f},{0.13f,0.08f,0.205f},trim);

    if(appearance[4]>0 && !hasChestplate) {
        AppendPlayerBox(output,anchor,yaw,{0.0f,1.08f,0.205f},{0.30f,0.25f,0.045f},armour);
        AppendPlayerBox(output,anchor,yaw,{-0.43f,1.34f,0.0f},{0.17f,0.12f,0.18f},armour);
        AppendPlayerBox(output,anchor,yaw,{0.43f,1.34f,0.0f},{0.17f,0.12f,0.18f},armour);
    }

    EquipmentVisualProfile equipment;
    if (hasHelmet && EquipmentRegistry::ResolveArmor(inventory, 0u, equipment)) {
        const Vec3 pivot = AttachmentSystem::Socket(EquipmentSocket::Head);
        AppendPlayerBoxAnimated(output,anchor,yaw,{0.0f,1.72f,0.015f},
            {0.275f,0.17f,0.265f},equipment.material,pivot,{pose.head_pitch,pose.head_yaw,0.0f});
        AppendPlayerBoxAnimated(output,anchor,yaw,{0.0f,1.60f,0.245f},
            {0.245f,0.045f,0.035f},equipment.material,pivot,{pose.head_pitch,pose.head_yaw,0.0f});
    }
    if (hasChestplate && EquipmentRegistry::ResolveArmor(inventory, 1u, equipment)) {
        const Vec3 pivot = AttachmentSystem::Socket(EquipmentSocket::Torso);
        AppendPlayerBoxAnimated(output,anchor,yaw,{0.0f,1.08f,0.205f},
            {0.345f,0.365f,0.065f},equipment.material,pivot,{pose.torso_pitch,0.0f,0.0f});
        AppendPlayerBoxAnimated(output,anchor,yaw,{-0.43f,1.34f,0.0f},
            {0.18f,0.13f,0.18f},equipment.material,leftArmPivot,{pose.left_arm_pitch,0.0f,0.0f});
        AppendPlayerBoxAnimated(output,anchor,yaw,{0.43f,1.34f,0.0f},
            {0.18f,0.13f,0.18f},equipment.material,rightArmPivot,{pose.right_arm_pitch,0.0f,0.0f});
    }
    if (hasLeggings && EquipmentRegistry::ResolveArmor(inventory, 2u, equipment)) {
        AppendPlayerBoxAnimated(output,anchor,yaw,{-0.17f,0.43f+stride,0.0f},
            {0.175f,0.36f,0.175f},equipment.material,
            AttachmentSystem::LeftLegPivot(),{pose.left_leg_pitch,0.0f,0.0f});
        AppendPlayerBoxAnimated(output,anchor,yaw,{0.17f,0.43f-stride,0.0f},
            {0.175f,0.36f,0.175f},equipment.material,
            AttachmentSystem::RightLegPivot(),{pose.right_leg_pitch,0.0f,0.0f});
    }
    if (hasBoots && EquipmentRegistry::ResolveArmor(inventory, 3u, equipment)) {
        AppendPlayerBoxAnimated(output,anchor,yaw,{-0.17f,0.105f+stride,0.035f},
            {0.175f,0.115f,0.225f},equipment.material,
            AttachmentSystem::LeftLegPivot(),{pose.left_leg_pitch,0.0f,0.0f});
        AppendPlayerBoxAnimated(output,anchor,yaw,{0.17f,0.105f-stride,0.035f},
            {0.175f,0.115f,0.225f},equipment.material,
            AttachmentSystem::RightLegPivot(),{pose.right_leg_pitch,0.0f,0.0f});
    }

    // Held tools use the animated right-hand socket. First-person remains
    // the existing FirstPersonRenderer, so the game has no duplicate viewmodel.
    if (EquipmentRegistry::ResolveHeldWeapon(inventory, equipment)) {
        const Vec3 wood{0.48f,0.31f,0.16f};
        const Vec3 rightPivot = AttachmentSystem::RightArmPivot();
        AppendPlayerBoxAnimated(output,anchor,yaw,{0.43f,0.51f,0.10f},
            {0.035f,0.17f,0.035f},{wood.x,wood.y,wood.z},rightPivot,{pose.right_arm_pitch + animated.weapon_pitch,animated.right_arm_roll,0.0f});
        if (equipment.key.find("_sword") != std::string_view::npos) {
            AppendPlayerBoxAnimated(output,anchor,yaw,{0.43f,0.25f,0.10f},
                {0.045f,0.20f,0.028f},equipment.material,rightPivot,{pose.right_arm_pitch + animated.weapon_pitch,animated.right_arm_roll,0.0f});
            AppendPlayerBoxAnimated(output,anchor,yaw,{0.43f,0.43f,0.10f},
                {0.09f,0.025f,0.04f},equipment.material,rightPivot,{pose.right_arm_pitch,0.0f,0.0f});
        } else if (equipment.key.find("_pickaxe") != std::string_view::npos) {
            AppendPlayerBoxAnimated(output,anchor,yaw,{0.43f,0.76f,0.10f},
                {0.18f,0.035f,0.04f},equipment.material,rightPivot,{pose.right_arm_pitch,0.0f,0.0f});
        } else if (equipment.key.find("_axe") != std::string_view::npos) {
            AppendPlayerBoxAnimated(output,anchor,yaw,{0.54f,0.70f,0.10f},
                {0.095f,0.12f,0.05f},equipment.material,rightPivot,{pose.right_arm_pitch,0.0f,0.0f});
        } else if (equipment.key.find("_shovel") != std::string_view::npos) {
            AppendPlayerBoxAnimated(output,anchor,yaw,{0.43f,0.76f,0.10f},
                {0.065f,0.11f,0.04f},equipment.material,rightPivot,{pose.right_arm_pitch,0.0f,0.0f});
        } else {
            AppendPlayerBoxAnimated(output,anchor,yaw,{0.54f,0.71f,0.10f},
                {0.12f,0.03f,0.035f},equipment.material,rightPivot,{pose.right_arm_pitch,0.0f,0.0f});
        }
    }
    if (EquipmentRegistry::ResolveStowedSword(inventory, equipment)) {
        const Vec3 pivot = AttachmentSystem::Socket(EquipmentSocket::Back);
        const std::array<float,3> sheath{{0.27f,0.19f,0.13f}};
        AppendPlayerBoxAnimated(output,anchor,yaw,{0.0f,0.90f,-0.23f},
            {0.035f,0.19f,0.035f},sheath,pivot,{0.0f,0.0f,-0.42f});
        AppendPlayerBoxAnimated(output,anchor,yaw,{0.0f,1.23f,-0.23f},
            {0.045f,0.22f,0.025f},equipment.material,pivot,{0.0f,0.0f,-0.42f});
        AppendPlayerBoxAnimated(output,anchor,yaw,{0.0f,1.04f,-0.23f},
            {0.09f,0.025f,0.04f},equipment.material,pivot,{0.0f,0.0f,-0.42f});
    }
    if(accessory==1) {
        AppendPlayerBox(output,anchor,yaw,{-0.34f,1.42f,0.0f},{0.20f,0.12f,0.22f},trim);
    } else if(accessory==2) {
        AppendPlayerBox(output,anchor,yaw,{0.0f,1.00f,-0.235f},{0.30f,0.62f,0.035f},hair);
    } else if(accessory==3) {
        AppendPlayerBox(output,anchor,yaw,{0.0f,1.26f,0.25f},{0.075f,0.085f,0.025f},trim);
    } else if(accessory==4) {
        AppendPlayerBox(output,anchor,yaw,{0.0f,2.03f,-0.015f},{0.27f,0.035f,0.26f},trim);
    } else if(accessory==5) {
        AppendPlayerBox(output,anchor,yaw,{0.0f,1.08f,-0.245f},{0.22f,0.30f,0.09f},armour);
    }
}

void Player::Update(const VoxelWorld& world, float deltaSeconds) {
    const BlockId bodyBlock = world.GetBlock(FloorToInt(position.x),
                                               FloorToInt(position.y + 0.65f),
                                               FloorToInt(position.z));
    const std::uint8_t inFluid =
        (bodyBlock == BlockId::Water || bodyBlock == BlockId::FlowingWater) ? 1u :
        (bodyBlock == BlockId::Lava || bodyBlock == BlockId::FlowingLava) ? 2u : 0u;
    fluidState = inFluid;
    const bool wasGrounded = grounded;
    const float incomingFallSpeed = std::max(0.0f, -verticalVelocity);
    const float safeDelta = std::clamp(deltaSeconds, 0.0f, 0.05f);
    if (actionAmount > 0.0f) {
        actionAmount = std::max(0.0f, actionAmount - safeDelta * 4.2f);
        if (actionAmount <= 0.001f) { actionAmount = 0.0f; actionKind = 0u; }
    }
    MfPlayerState state = ToRustPlayerState(*this);
    const float inputX = state.movement_x;
    const float inputY = state.movement_y;
    float crouchMultiplier = 1.0f;
    if (crouching) {
        crouchMultiplier = std::clamp(crouchSpeedMultiplier, 0.25f, 1.0f);
        state.movement_x *= crouchMultiplier;
        state.movement_y *= crouchMultiplier;
    }
    const float safeSpeedMultiplier = std::clamp(speedMultiplier, 0.25f, 3.0f);
    state.movement_x *= safeSpeedMultiplier;
    state.movement_y *= safeSpeedMultiplier;

    // Crouching movement requires support at the same foot height. It cannot
    // climb a block or walk off an edge; an explicit jump remains available.
    if (crouching && grounded && deltaSeconds > 0.0f && inFluid == 0 &&
        (std::abs(state.movement_x) + std::abs(state.movement_y)) > 0.001f) {
        const float forwardX = std::cos(yaw), forwardZ = std::sin(yaw);
        const float rightX = -forwardZ, rightZ = forwardX;
        const float moveSpeed = 5.0f * safeSpeedMultiplier * crouchMultiplier * deltaSeconds;
        const float nextX = position.x + (forwardX * state.movement_y + rightX * state.movement_x) * moveSpeed;
        const float nextZ = position.z + (forwardZ * state.movement_y + rightZ * state.movement_x) * moveSpeed;
        const int supportY = FloorToInt(position.y - 0.06f);
        const int cellX = FloorToInt(nextX), cellZ = FloorToInt(nextZ);
        const bool sameLevelSupport = world.IsSolid(cellX, supportY, cellZ);
        const bool oneBlockStep = world.IsSolid(cellX, supportY + 1, cellZ);
        if (!sameLevelSupport || oneBlockStep) {
            state.movement_x = 0.0f;
            state.movement_y = 0.0f;
        }
    }
    minefade_player_update(&state, deltaSeconds, inFluid, WorldSolidForRust,
                           const_cast<VoxelWorld*>(&world));
    ApplyRustPlayerState(*this, state);
    if (!wasGrounded && grounded && incomingFallSpeed > 0.45f) {
        landingAmount = std::clamp(incomingFallSpeed / 8.0f, 0.0f, 1.0f);
    } else {
        landingAmount = std::max(0.0f, landingAmount - safeDelta * 3.8f);
    }
    // Preserve the raw joystick intent; the speed multiplier is applied each
    // simulation step so toggling crouch on/off never leaves stale movement.
    movementX = inputX;
    movementY = inputY;
}

bool Inventory::EquipArmorFromSlot(std::size_t slot) {
    if (slot >= counts.size() || counts[slot] == 0u) return false;
    const std::uint16_t itemId = static_cast<std::uint16_t>(counts[slot] / 1000u);
    const BlockDefinition* definition = GetBlockDefinition(static_cast<BlockId>(itemId));
    if (definition == nullptr) return false;
    const std::string_view key(definition->key);
    std::size_t armorSlot = 4u;
    if (definition->armorSlot < equippedArmor.size()) {
        armorSlot = definition->armorSlot;
    } else if (key.find("_helmet") != std::string_view::npos) armorSlot = 0u;
    else if (key.find("_chestplate") != std::string_view::npos) armorSlot = 1u;
    else if (key.find("_leggings") != std::string_view::npos) armorSlot = 2u;
    else if (key.find("_boots") != std::string_view::npos) armorSlot = 3u;
    if (armorSlot >= equippedArmor.size()) return false;
    const std::uint16_t previous = equippedArmor[armorSlot];
    if (previous != 0u && !CanAdd(previous, 1u)) return false;
    counts[slot] = 0u;
    toolDurability[slot] = 0u;
    if (previous != 0u && !Add(previous, 1u)) return false;
    equippedArmor[armorSlot] = itemId;
    return true;
}

bool Inventory::UnequipArmor(std::size_t armorSlot) {
    if (armorSlot >= equippedArmor.size()) return false;
    const std::uint16_t itemId = equippedArmor[armorSlot];
    if (itemId == 0u || !CanAdd(itemId, 1u) || !Add(itemId, 1u)) return false;
    equippedArmor[armorSlot] = 0u;
    return true;
}

bool Inventory::CanAdd(std::uint16_t itemId, std::uint16_t amount) const {
    const BlockDefinition* definition = GetBlockDefinition(static_cast<BlockId>(itemId));
    if (definition == nullptr) return false;
    return minefade_inventory_can_add(
        counts.data(), static_cast<std::uint32_t>(counts.size()),
        itemId, amount, definition->stackLimit) != 0;
}

bool Inventory::Add(std::uint16_t itemId, std::uint16_t amount) {
    const BlockDefinition* definition = GetBlockDefinition(static_cast<BlockId>(itemId));
    if (definition == nullptr) return false;
    // Rust preflights the whole insertion before touching the encoded slots.
    if (minefade_inventory_add(
            counts.data(), static_cast<std::uint32_t>(counts.size()),
            itemId, amount, definition->stackLimit) == 0) return false;
    const std::uint16_t maximum = MaxToolDurability(definition);
    if (maximum > 0u) {
        for (std::size_t slot = 0; slot < counts.size(); ++slot) {
            if (counts[slot] / 1000u == itemId && toolDurability[slot] == 0u)
                toolDurability[slot] = maximum;
        }
    }
    return true;
}

std::uint16_t Inventory::SelectedItemId() const {
    return minefade_inventory_selected_item_id(
        counts.data(), static_cast<std::uint32_t>(counts.size()),
        static_cast<std::uint32_t>(selectedSlot));
}

bool Inventory::ConsumeSelected(std::uint16_t amount) {
    const bool consumed = minefade_inventory_consume_selected(
        counts.data(), static_cast<std::uint32_t>(counts.size()),
        static_cast<std::uint32_t>(selectedSlot), amount) != 0;
    if (consumed && selectedSlot < counts.size() && counts[selectedSlot] == 0u)
        toolDurability[selectedSlot] = 0u;
    return consumed;
}

std::uint16_t Inventory::SlotItemMaxDurability(std::size_t slot) const {
    if (slot >= counts.size() || counts[slot] == 0u) return 0u;
    const std::uint16_t itemId = static_cast<std::uint16_t>(counts[slot] / 1000u);
    const BlockDefinition* definition = GetBlockDefinition(static_cast<BlockId>(itemId));
    return MaxToolDurability(definition);
}

std::uint16_t Inventory::SlotItemDurability(std::size_t slot) const {
    const std::uint16_t maximum = SlotItemMaxDurability(slot);
    if (maximum == 0u) return 0u;
    return toolDurability[slot] == 0u ? maximum
        : std::min(toolDurability[slot], maximum);
}

std::uint16_t Inventory::SelectedItemMaxDurability() const {
    return SlotItemMaxDurability(selectedSlot);
}

std::uint16_t Inventory::SelectedItemDurability() const {
    return SlotItemDurability(selectedSlot);
}

bool Inventory::DamageSelectedItem(std::uint16_t amount) {
    if (amount == 0u || selectedSlot >= counts.size() || counts[selectedSlot] == 0u) return false;
    const std::uint16_t maximum = SelectedItemMaxDurability();
    if (maximum == 0u) return false;
    std::uint16_t& remaining = toolDurability[selectedSlot];
    if (remaining == 0u) remaining = maximum;
    else remaining = std::min(remaining, maximum);
    if (amount >= remaining) {
        counts[selectedSlot] = 0u;
        remaining = 0u;
    } else {
        remaining = static_cast<std::uint16_t>(remaining - amount);
    }
    return true;
}

std::uint16_t Inventory::CountItem(std::uint16_t itemId) const {
    std::uint32_t total = 0u;
    for (const std::uint32_t encoded : counts) {
        if (encoded / 1000u == itemId) total += encoded % 1000u;
    }
    return static_cast<std::uint16_t>(std::min<std::uint32_t>(total, 65535u));
}

bool Inventory::ConsumeItem(std::uint16_t itemId, std::uint16_t amount) {
    if (itemId == 0u || amount == 0u || CountItem(itemId) < amount) return false;
    std::uint16_t remaining = amount;
    for (std::size_t slot = 0; slot < counts.size(); ++slot) {
        std::uint32_t& encoded = counts[slot];
        if (encoded / 1000u != itemId) continue;
        const std::uint16_t current = static_cast<std::uint16_t>(encoded % 1000u);
        const std::uint16_t take = std::min(current, remaining);
        const std::uint16_t after = static_cast<std::uint16_t>(current - take);
        encoded = after == 0u ? 0u : static_cast<std::uint32_t>(itemId) * 1000u + after;
        if (after == 0u) toolDurability[slot] = 0u;
        remaining = static_cast<std::uint16_t>(remaining - take);
        if (remaining == 0u) return true;
    }
    return remaining == 0u;
}

bool Inventory::MoveOrMergeSlot(std::size_t source, std::size_t destination) {
    if (source >= counts.size() || destination >= counts.size() || source == destination)
        return false;
    const std::uint16_t sourceId = static_cast<std::uint16_t>(counts[source] / 1000u);
    const BlockDefinition* definition = sourceId == 0u
        ? nullptr : GetBlockDefinition(static_cast<BlockId>(sourceId));
    if (sourceId != 0u && definition == nullptr) return false;
    const std::uint16_t stackLimit = definition != nullptr && definition->stackLimit > 0u
        ? definition->stackLimit : 64u;
    return minefade_inventory_move_or_merge(
        counts.data(), toolDurability.data(), static_cast<std::uint32_t>(counts.size()),
        static_cast<std::uint32_t>(source), static_cast<std::uint32_t>(destination),
        stackLimit, SlotItemMaxDurability(source) > 0u ? 1u : 0u,
        SlotItemMaxDurability(destination) > 0u ? 1u : 0u) != 0u;
}

bool Inventory::SplitStack(std::size_t source, std::size_t destination) {
    if (source >= counts.size() || destination >= counts.size() || source == destination)
        return false;
    const std::uint16_t itemId = static_cast<std::uint16_t>(counts[source] / 1000u);
    const BlockDefinition* definition = GetBlockDefinition(static_cast<BlockId>(itemId));
    if (definition == nullptr) return false;
    const std::uint16_t stackLimit = definition->stackLimit > 0u
        ? definition->stackLimit : 64u;
    return minefade_inventory_split_stack(
        counts.data(), toolDurability.data(), static_cast<std::uint32_t>(counts.size()),
        static_cast<std::uint32_t>(source), static_cast<std::uint32_t>(destination),
        stackLimit, SlotItemMaxDurability(source) > 0u ? 1u : 0u) != 0u;
}

bool Inventory::RemoveFromSlot(std::size_t slot, std::uint16_t amount,
                               std::uint16_t* itemIdOutput) {
    if (slot >= counts.size() || amount == 0u) return false;
    const std::uint32_t encoded = counts[slot];
    const std::uint16_t itemId = static_cast<std::uint16_t>(encoded / 1000u);
    const std::uint16_t current = static_cast<std::uint16_t>(encoded % 1000u);
    if (itemId == 0u || current < amount ||
        GetBlockDefinition(static_cast<BlockId>(itemId)) == nullptr) return false;
    const std::uint16_t remaining = static_cast<std::uint16_t>(current - amount);
    counts[slot] = remaining == 0u ? 0u :
        static_cast<std::uint32_t>(itemId) * 1000u + remaining;
    if (remaining == 0u) toolDurability[slot] = 0u;
    if (itemIdOutput != nullptr) *itemIdOutput = itemId;
    return true;
}

void DroppedItemSystem::SetModOptions(float pickupRadius, float lifetimeSeconds) {
    pickupRadius_ = std::clamp(pickupRadius, 0.8f, 4.0f);
    lifetimeSeconds_ = std::clamp(lifetimeSeconds, 30.0f, 900.0f);
}

void DroppedItemSystem::Spawn(const Vec3& position, std::uint16_t itemId, std::uint16_t amount) {
    if (itemId == 0u || amount == 0u || GetBlockDefinition(static_cast<BlockId>(itemId)) == nullptr) return;
    const float angle = static_cast<float>(++spawnSequence_) * 2.39996323f;
    DroppedItem item;
    item.position = position;
    item.velocity = {std::cos(angle) * 0.85f, 2.25f, std::sin(angle) * 0.85f};
    item.itemId = itemId;
    item.amount = amount;
    item.age = 0.0f;
    drops_.push_back(item);
}

std::size_t DroppedItemSystem::Update(const VoxelWorld& world, const Player& player, Inventory& inventory,
                                      float deltaSeconds, std::uint16_t* lastPickedItemId) {
    const float dt = std::clamp(deltaSeconds, 0.0f, 0.05f);
    std::size_t pickedUp = 0u;
    for (auto it = drops_.begin(); it != drops_.end();) {
        DroppedItem& item = *it;
        MfDroppedItemState state{
            item.position.x, item.position.y, item.position.z,
            item.velocity.x, item.velocity.y, item.velocity.z, item.age
        };
        minefade_dropped_item_update(&state, dt, WorldSolidForRust,
                                     const_cast<VoxelWorld*>(&world));
        item.position = {state.x, state.y, state.z};
        item.velocity = {state.velocity_x, state.velocity_y, state.velocity_z};
        item.age = state.age;
        if (item.age >= lifetimeSeconds_ || item.position.y < -2.0f) {
            it = drops_.erase(it);
            continue;
        }

        if (item.age >= 0.55f) {
            const float dx = item.position.x - player.position.x;
            const float dy = item.position.y - (player.position.y + 0.85f);
            const float dz = item.position.z - player.position.z;
            if (dx * dx + dy * dy + dz * dz <= pickupRadius_ * pickupRadius_ &&
                inventory.Add(item.itemId, item.amount)) {
                pickedUp += item.amount;
                if (lastPickedItemId != nullptr) *lastPickedItemId = item.itemId;
                it = drops_.erase(it);
                continue;
            }
        }
        ++it;
    }
    return pickedUp;
}

void DroppedItemSystem::AppendMesh(std::vector<WorldVertex>& output, const CameraFrustum* frustum) const {
    for (const DroppedItem& item : drops_) {
        if (frustum != nullptr && !frustum->IntersectsAabb(
                item.position.x-0.20f,item.position.y-0.20f,item.position.z-0.20f,
                item.position.x+0.20f,item.position.y+0.20f,item.position.z+0.20f)) continue;
        const BlockId block=static_cast<BlockId>(item.itemId);
        const float spin=item.age*1.45f;
        const float bob=std::sin(item.age*3.4f)*0.055f;
        AppendAnimatedTexturedBlockCube(output,block,item.position,
            {0.13f,0.13f,0.13f},spin,bob);
    }
}

void EntitySystem::SpawnInitial(const VoxelWorld& world) {
    if (initialized_) return;
    constexpr std::array<Vec3, 3> positions{{{5.0f, 0.0f, 5.0f}, {11.0f, 0.0f, 4.0f}, {13.0f, 0.0f, 12.0f}}};
    entities_.reserve(32u);
    for (std::size_t i = 0; i < positions.size(); ++i) {
        Entity entity;
        entity.position = positions[i];
        entity.position.y = static_cast<float>(world.GetSurfaceHeight(
            FloorToInt(entity.position.x), FloorToInt(entity.position.z))) + 1.0f;
        entity.phase = static_cast<float>(i) * 2.0f;
        entity.speed = 0.18f + static_cast<float>(i) * 0.07f;
        entity.kind = static_cast<int>(i % 3u);
        entity.behaviorTimer = 2.0f + static_cast<float>(i) * 1.7f;
        entities_.push_back(entity);
    }
    initialized_ = true;
}

bool EntitySystem::SpawnEntity(const Vec3& nearPosition, int kind, const VoxelWorld& world) {
    if (entities_.size() >= maxEntities_ || kind < 0 || kind > 6) return false;
    const float index = static_cast<float>(entities_.size());
    const float angle = index * 2.39996323f;
    const float radius = spawnRadius_ + std::fmod(index, 3.0f) * 0.35f;
    Entity entity;
    entity.position.x = nearPosition.x + std::cos(angle) * radius;
    entity.position.z = nearPosition.z + std::sin(angle) * radius;
    entity.position.y = static_cast<float>(world.GetSurfaceHeight(
        FloorToInt(entity.position.x), FloorToInt(entity.position.z))) + 1.0f;
    entity.phase = animationTime_ + index * 0.73f;
    entity.speed = 0.12f + std::fmod(index, 4.0f) * 0.025f;
    entity.kind = kind;
    entity.health = kind == 5 ? 10.0f : (kind == 4 ? 8.0f : 5.0f);
    entity.hostile = kind == 4 || kind == 5;
    entity.attackDamage = kind == 5 ? 3.0f : 2.0f;
    entity.behaviorTimer = 2.5f + std::fmod(index * 0.87f, 4.0f);
    entities_.push_back(entity);
    return true;
}

bool EntitySystem::SpawnModEntity(const Vec3& nearPosition, int kind, float health,
                                  float damage, bool hostile, const VoxelWorld& world) {
    if (entities_.size() >= maxEntities_ || kind < 64 ||
        !std::isfinite(health) || !std::isfinite(damage) ||
        health < 1.0f || health > 10000.0f || damage < 0.0f || damage > 100.0f)
        return false;
    const float index = static_cast<float>(entities_.size());
    const float angle = index * 2.39996323f;
    const float radius = spawnRadius_ + std::fmod(index, 3.0f) * 0.35f;
    Entity entity;
    entity.position.x = nearPosition.x + std::cos(angle) * radius;
    entity.position.z = nearPosition.z + std::sin(angle) * radius;
    entity.position.y = static_cast<float>(world.GetSurfaceHeight(
        FloorToInt(entity.position.x), FloorToInt(entity.position.z))) + 1.0f;
    entity.phase = animationTime_ + index * 0.73f;
    entity.speed = 0.16f;
    entity.kind = kind;
    entity.health = health;
    entity.attackDamage = damage;
    entity.hostile = hostile;
    entity.modded = true;
    entity.behaviorTimer = 2.0f + std::fmod(index * 0.87f, 3.0f);
    entities_.push_back(entity);
    return true;
}

bool EntitySystem::ToggleCarry(const Player& player, const VoxelWorld& world, float maxDistance) {
    if (!std::isfinite(maxDistance) || maxDistance <= 0.0f) return false;
    for (Entity& entity : entities_) {
        if (!entity.carried) continue;
        const float forwardX = std::cos(player.yaw);
        const float forwardZ = std::sin(player.yaw);
        entity.carried = false;
        entity.position.x = player.position.x + forwardX * 0.95f;
        entity.position.z = player.position.z + forwardZ * 0.95f;
        entity.position.y = static_cast<float>(world.GetSurfaceHeight(
            FloorToInt(entity.position.x), FloorToInt(entity.position.z))) + 1.0f;
        entity.verticalVelocity = 0.0f;
        entity.grounded = true;
        entity.behavior = 0;
        entity.behaviorTimer = 0.5f;
        return true;
    }

    const Vec3 origin = player.CameraPosition();
    const float forwardX = std::cos(player.yaw);
    const float forwardZ = std::sin(player.yaw);
    const float maxDistanceSquared = maxDistance * maxDistance;
    std::size_t best = entities_.size();
    float bestDistanceSquared = maxDistanceSquared;
    for (std::size_t index = 0; index < entities_.size(); ++index) {
        const Entity& entity = entities_[index];
        if (entity.hostile || entity.carried) continue;
        const float dx = entity.position.x - origin.x;
        const float dy = entity.position.y + 0.7f - origin.y;
        const float dz = entity.position.z - origin.z;
        const float distanceSquared = dx * dx + dy * dy + dz * dz;
        if (!std::isfinite(distanceSquared) || distanceSquared <= 0.01f ||
            distanceSquared > bestDistanceSquared) continue;
        const float distance = std::sqrt(distanceSquared);
        const float facing = (dx * forwardX + dz * forwardZ) / distance;
        if (facing < 0.62f) continue;
        best = index;
        bestDistanceSquared = distanceSquared;
    }
    if (best == entities_.size()) return false;
    Entity& entity = entities_[best];
    entity.carried = true;
    entity.behavior = 0;
    entity.behaviorTimer = 0.0f;
    entity.verticalVelocity = 0.0f;
    entity.knockbackVelocity = {};
    entity.grounded = false;
    return true;
}

bool EntitySystem::HasDamageableNearest(const Vec3& origin, const Vec3& direction,
                                        float maxDistance) const {
    if (!std::isfinite(maxDistance) || maxDistance <= 0.0f) return false;
    const float directionLength = std::sqrt(std::max(
        direction.x * direction.x + direction.y * direction.y + direction.z * direction.z,
        0.000001f));
    const Vec3 forward{direction.x / directionLength,
                       direction.y / directionLength,
                       direction.z / directionLength};
    const float maximumDistanceSquared = maxDistance * maxDistance;
    for (const Entity& entity : entities_) {
        if (!entity.hostile || entity.hitCooldown > 0.0f) continue;
        const Vec3 delta{entity.position.x - origin.x,
                         entity.position.y + 0.7f - origin.y,
                         entity.position.z - origin.z};
        const float distanceSquared = delta.x * delta.x + delta.y * delta.y + delta.z * delta.z;
        if (!std::isfinite(distanceSquared) || distanceSquared > maximumDistanceSquared ||
            distanceSquared < 0.01f) continue;
        const float distance = std::sqrt(distanceSquared);
        const float facing = (delta.x * forward.x + delta.y * forward.y + delta.z * forward.z) / distance;
        if (facing >= 0.72f) return true;
    }
    return false;
}

bool EntitySystem::DamageNearest(const Vec3& origin, const Vec3& direction,
                                 float maxDistance, float damage,
                                 bool* defeated, int* defeatedKind,
                                 Vec3* defeatedPosition) {
    if (defeated != nullptr) *defeated = false;
    if (defeatedKind != nullptr) *defeatedKind = -1;
    if (!std::isfinite(maxDistance) || !std::isfinite(damage) ||
        maxDistance <= 0.0f || damage <= 0.0f) return false;

    const float directionLength = std::sqrt(std::max(
        direction.x * direction.x + direction.y * direction.y + direction.z * direction.z,
        0.000001f));
    const Vec3 forward{direction.x / directionLength,
                       direction.y / directionLength,
                       direction.z / directionLength};
    const float maximumDistanceSquared = maxDistance * maxDistance;
    std::size_t bestIndex = entities_.size();
    float bestDistanceSquared = maximumDistanceSquared;
    for (std::size_t index = 0; index < entities_.size(); ++index) {
        const Entity& entity = entities_[index];
        if (!entity.hostile || entity.hitCooldown > 0.0f) continue;
        const Vec3 delta{entity.position.x - origin.x,
                         entity.position.y + 0.7f - origin.y,
                         entity.position.z - origin.z};
        const float distanceSquared = delta.x * delta.x + delta.y * delta.y + delta.z * delta.z;
        if (!std::isfinite(distanceSquared) || distanceSquared > bestDistanceSquared ||
            distanceSquared < 0.01f) continue;
        const float distance = std::sqrt(distanceSquared);
        const float facing = (delta.x * forward.x + delta.y * forward.y + delta.z * forward.z) / distance;
        if (facing < 0.72f) continue;
        bestDistanceSquared = distanceSquared;
        bestIndex = index;
    }
    if (bestIndex == entities_.size()) return false;

    Entity& target = entities_[bestIndex];
    target.health = std::max(0.0f, target.health - damage);
    target.hitCooldown = 0.35f;
    target.knockbackVelocity.x += forward.x * 3.2f;
    target.knockbackVelocity.z += forward.z * 3.2f;
    target.verticalVelocity = std::max(target.verticalVelocity, 2.2f);
    target.grounded = false;
    const Vec3 impact = target.position;
    for (int particle = 0; particle < 7; ++particle) {
        const float angle = static_cast<float>(particle) * 0.8975979f;
        hitParticles_.push_back({{impact.x, impact.y + 0.62f, impact.z},
            {std::cos(angle) * 1.35f, 1.0f + static_cast<float>(particle % 3) * 0.18f,
             std::sin(angle) * 1.35f}, 0.0f});
    }
    target.visualState = 1u;
    target.behavior = 3;
    target.behaviorTimer = 1.0f;
    if (target.health <= 0.0f) {
        if (defeated != nullptr) *defeated = true;
        if (defeatedKind != nullptr) *defeatedKind = target.kind;
        if (defeatedPosition != nullptr) *defeatedPosition = target.position;
        entities_.erase(entities_.begin() + static_cast<std::ptrdiff_t>(bestIndex));
    }
    return true;
}

void EntitySystem::SetSpeedMultiplier(float multiplier) {
    speedMultiplier_ = std::clamp(multiplier, 0.5f, 2.0f);
}

void EntitySystem::SetModOptions(float passiveSpeed, float hostileSpeed, float fleeRadius,
                                  float alertRadius, float spawnRadius, int maxEntities,
                                  float ambientSpawnInterval, float ambientSpawnDistance,
                                  int passiveEntityCap) {
    passiveSpeedMultiplier_ = std::clamp(passiveSpeed, 0.5f, 2.0f);
    hostileSpeedMultiplier_ = std::clamp(hostileSpeed, 0.5f, 2.0f);
    fleeRadius_ = std::clamp(fleeRadius, 2.0f, 16.0f);
    alertRadius_ = std::clamp(alertRadius, 4.0f, 32.0f);
    spawnRadius_ = std::clamp(spawnRadius, 1.0f, 8.0f);
    maxEntities_ = static_cast<std::size_t>(std::clamp(maxEntities, 8, 128));
    ambientSpawnInterval_ = ambientSpawnInterval <= 0.0f ? 0.0f
        : std::clamp(ambientSpawnInterval, 30.0f, 900.0f);
    ambientSpawnDistance_ = std::clamp(ambientSpawnDistance, 8.0f, 48.0f);
    passiveEntityCap_ = std::clamp(passiveEntityCap, 1, 64);
    ambientSpawnElapsed_ = 0.0f;
    if (entities_.size() > maxEntities_) entities_.resize(maxEntities_);
}

void EntitySystem::Update(const VoxelWorld& world, const Player& player, float deltaSeconds) {
    const float dt = std::clamp(deltaSeconds, 0.0f, 0.05f);
    animationTime_ = std::fmod(animationTime_ + dt, 4096.0f);
    for (HitParticle& particle : hitParticles_) {
        particle.age += dt; particle.velocity.y -= 2.2f * dt;
        particle.position.x += particle.velocity.x * dt;
        particle.position.y += particle.velocity.y * dt;
        particle.position.z += particle.velocity.z * dt;
    }
    hitParticles_.erase(std::remove_if(hitParticles_.begin(), hitParticles_.end(),
        [](const HitParticle& particle) { return particle.age >= 0.32f; }), hitParticles_.end());
    for (Entity& entity : entities_) {
        if (entity.carried) {
            const float forwardX = std::cos(player.yaw);
            const float forwardZ = std::sin(player.yaw);
            entity.position = {
                player.position.x + forwardX * 0.78f,
                player.position.y + 1.02f,
                player.position.z + forwardZ * 0.78f
            };
            entity.verticalVelocity = 0.0f;
            entity.knockbackVelocity = {};
            entity.movementAmount = 0.0f;
            if (entity.visualState != 0u) {
                entity.previousVisualState = entity.visualState;
                entity.visualState = 0u;
                entity.previousAnimationStateClock = entity.animationStateClock;
                entity.animationStateClock = 0.0f;
                entity.animationEventClock = 0.0f;
                entity.animationEventState = 0u;
                entity.visualTransitionSeconds = 0.0f;
            }
            entity.behavior = 0;
            continue;
        }
        const Vec3 previousPosition = entity.position;
        const std::uint8_t previousVisualState = entity.visualState;
        entity.animationClock = std::fmod(entity.animationClock + dt, 4096.0f);
        entity.animationStateClock = std::min(4096.0f, entity.animationStateClock + dt);
        entity.hitCooldown = std::max(0.0f, entity.hitCooldown - dt);
        const float towardX = player.position.x - entity.position.x;
        const float towardZ = player.position.z - entity.position.z;
        const float distanceSquared = towardX * towardX + towardZ * towardZ;
        const bool passive = !entity.hostile;
        const float fleeDistanceSquared = fleeRadius_ * fleeRadius_;
        const float alertDistanceSquared = alertRadius_ * alertRadius_;
        const bool closeForFlee = passive && distanceSquared < fleeDistanceSquared;
        const bool closeForPursuit = !passive && distanceSquared < alertDistanceSquared && distanceSquared > 2.0f;

        if (closeForFlee) {
            entity.behavior = 1;
            entity.behaviorTimer = 0.9f;
        } else if (closeForPursuit) {
            entity.behavior = 3;
            entity.behaviorTimer = 0.4f;
        } else if (entity.behavior == 1 || entity.behavior == 3) {
            entity.behaviorTimer -= dt;
            if (entity.behaviorTimer <= 0.0f) {
                entity.behavior = 0;
                entity.behaviorTimer = passive ? 3.2f : 0.5f;
            }
        }

        if (entity.behavior == 2) {
            entity.behaviorTimer -= dt;
            if (entity.behaviorTimer <= 0.0f) {
                entity.behavior = 0;
                entity.behaviorTimer = 3.5f + std::fmod(std::abs(std::sin(entity.phase)) * 3.0f, 2.5f);
            }
        } else if (entity.behavior == 0 && passive) {
            entity.behaviorTimer -= dt;
            if (entity.behaviorTimer <= 0.0f) {
                entity.behavior = 2;
                entity.behaviorTimer = 1.15f + std::fmod(std::abs(std::sin(entity.phase * 0.73f)), 0.55f);
            }
        }

        if (entity.behavior == 1 || entity.behavior == 3) {
            // Local steering: flee from the player or pursue it, preferring the
            // clearest of eight neighbouring directions when a block obstructs the direct path.
            const float sign = entity.behavior == 1 ? -1.0f : 1.0f;
            const float length = std::sqrt(std::max(distanceSquared, 0.0001f));
            const float desiredX = towardX / length * sign;
            const float desiredZ = towardZ / length * sign;
            const float speciesSpeed = passive ? passiveSpeedMultiplier_ : hostileSpeedMultiplier_;
            const float speed = entity.speed * speedMultiplier_ * speciesSpeed *
                (entity.behavior == 1 ? 2.8f : 1.65f);
            const float step = std::min(speed * dt, 0.12f);
            // Build a bounded 5x5 walkability snapshot around this entity.
            // Rust runs A* over at most 25 cells; diagonals cannot cut corners.
            constexpr int navSide = 5;
            const int feetCell = FloorToInt(entity.position.y + 0.25f);
            const int originX = FloorToInt(entity.position.x);
            const int originZ = FloorToInt(entity.position.z);
            std::uint32_t blockedMask = 0u;
            for (int nz = 0; nz < navSide; ++nz) {
                for (int nx = 0; nx < navSide; ++nx) {
                    if (nx == 2 && nz == 2) continue;
                    const int cellX = originX + nx - 2;
                    const int cellZ = originZ + nz - 2;
                    const bool solidAtFeet = world.IsSolid(cellX, feetCell, cellZ);
                    const bool solidAbove = world.IsSolid(cellX, feetCell + 1, cellZ);
                    const bool canStepUp = solidAtFeet && !solidAbove &&
                        !world.IsSolid(cellX, feetCell + 2, cellZ);
                    if (solidAtFeet && !canStepUp)
                        blockedMask |= (1u << static_cast<unsigned>(nz * navSide + nx));
                }
            }
            const int goalX = std::clamp(2 + static_cast<int>(std::lround(desiredX * 2.0f)), 0, 4);
            const int goalZ = std::clamp(2 + static_cast<int>(std::lround(desiredZ * 2.0f)), 0, 4);
            std::int32_t pathX = 0, pathZ = 0;
            if (minefade_navigation_find_step(goalX, goalZ, blockedMask, &pathX, &pathZ) != 0u) {
                const float pathLength = std::sqrt(static_cast<float>(pathX * pathX + pathZ * pathZ));
                if (pathLength > 0.0f) {
                    entity.position.x += static_cast<float>(pathX) / pathLength * step;
                    entity.position.z += static_cast<float>(pathZ) / pathLength * step;
                }
            } else {
                // Safe fallback if the local window has no route (e.g. enclosed entity).
                static constexpr float directions[8][2] = {
                    {1.0f,0.0f},{0.7071f,0.7071f},{0.0f,1.0f},{-0.7071f,0.7071f},
                    {-1.0f,0.0f},{-0.7071f,-0.7071f},{0.0f,-1.0f},{0.7071f,-0.7071f}
                };
                float bestAlignment = -2.0f;
                float bestX = entity.position.x, bestZ = entity.position.z;
                for (const auto& direction : directions) {
                    const float nextX = entity.position.x + direction[0] * step;
                    const float nextZ = entity.position.z + direction[1] * step;
                    const int blockX = FloorToInt(nextX), blockZ = FloorToInt(nextZ);
                    const bool blocked = world.IsSolid(blockX, feetCell, blockZ);
                    const bool canStepUp = blocked && !world.IsSolid(blockX, feetCell + 1, blockZ) &&
                        !world.IsSolid(blockX, feetCell + 2, blockZ);
                    if (blocked && !canStepUp) continue;
                    const float alignment = direction[0] * desiredX + direction[1] * desiredZ;
                    if (alignment > bestAlignment) { bestAlignment = alignment; bestX = nextX; bestZ = nextZ; }
                }
                if (bestAlignment > -1.0f) { entity.position.x = bestX; entity.position.z = bestZ; }
            }
            entity.phase = std::fmod(entity.phase + dt * speed * 7.0f, 4096.0f);
        } else if (entity.behavior == 2) {
            // Eating animals hold position and keep a slow animation clock.
            entity.phase = std::fmod(entity.phase + dt * 0.55f, 4096.0f);
        } else if (entity.modded) {
            entity.behaviorTimer -= dt;
            if (entity.behaviorTimer <= 0.0f) {
                entity.phase = std::fmod(entity.phase + 1.1f, 4096.0f);
                entity.behaviorTimer = 2.0f + std::abs(std::sin(entity.phase)) * 2.5f;
            }
            const float step = entity.speed * speedMultiplier_ * passiveSpeedMultiplier_ * dt * 0.45f;
            const float nextX = entity.position.x + std::cos(entity.phase) * step;
            const float nextZ = entity.position.z + std::sin(entity.phase) * step;
            const int feetCell = FloorToInt(entity.position.y + 0.25f);
            const int blockX = FloorToInt(nextX), blockZ = FloorToInt(nextZ);
            const bool blocked = world.IsSolid(blockX, feetCell, blockZ);
            const bool canStepUp = blocked &&
                !world.IsSolid(blockX, feetCell + 1, blockZ) &&
                !world.IsSolid(blockX, feetCell + 2, blockZ);
            if (!blocked || canStepUp) {
                entity.position.x = nextX;
                entity.position.z = nextZ;
            }
        } else {
            MfEntityState state{entity.position.x, entity.position.y, entity.position.z,
                                entity.phase, std::clamp(entity.speed * speedMultiplier_ *
                                    (passive ? passiveSpeedMultiplier_ : hostileSpeedMultiplier_), 0.0f, 3.0f), entity.kind};
            minefade_entity_update(&state, dt, WorldSolidForRust, WorldSurfaceForRust,
                                   const_cast<VoxelWorld*>(&world));
            entity.position = {state.x, previousPosition.y, state.z};
            entity.phase = state.phase;
        }

        // Apply combat knockback after AI steering so the impact is visible,
        // with axis-separated collision and exponential damping.
        if (std::abs(entity.knockbackVelocity.x) + std::abs(entity.knockbackVelocity.z) > 0.015f) {
            const float knockX = entity.knockbackVelocity.x * dt;
            const float knockZ = entity.knockbackVelocity.z * dt;
            const int feetCell = FloorToInt(entity.position.y + 0.25f);
            const int headCell = feetCell + 1;
            const int nextX = FloorToInt(entity.position.x + knockX);
            const int nextZ = FloorToInt(entity.position.z + knockZ);
            if (!world.IsSolid(nextX, feetCell, FloorToInt(entity.position.z)) &&
                !world.IsSolid(nextX, headCell, FloorToInt(entity.position.z)))
                entity.position.x += knockX;
            else
                entity.knockbackVelocity.x = 0.0f;
            if (!world.IsSolid(FloorToInt(entity.position.x), feetCell, nextZ) &&
                !world.IsSolid(FloorToInt(entity.position.x), headCell, nextZ))
                entity.position.z += knockZ;
            else
                entity.knockbackVelocity.z = 0.0f;
            const float damping = std::exp(-6.5f * dt);
            entity.knockbackVelocity.x *= damping;
            entity.knockbackVelocity.z *= damping;
        }
        UpdateEntityVerticalMotion(entity, world, dt);
        const float movedX = entity.position.x - previousPosition.x;
        const float movedZ = entity.position.z - previousPosition.z;
        const float movedDistance = std::sqrt(movedX*movedX + movedZ*movedZ);
        entity.movementAmount = movedDistance / std::max(dt, 0.001f);
        if (movedDistance > 0.0005f)
            entity.yaw = std::atan2(movedX, movedZ);
        const std::uint8_t nextVisualState = entity.behavior == 2 ? 2u
            : (entity.movementAmount > 0.035f ? 1u : 0u);
        if (nextVisualState != previousVisualState) {
            entity.previousVisualState = previousVisualState;
            entity.previousAnimationStateClock = entity.animationStateClock;
            entity.animationStateClock = 0.0f;
            entity.animationEventClock = 0.0f;
            entity.animationEventState = nextVisualState;
            entity.visualState = nextVisualState;
            entity.visualTransitionSeconds = 0.0f;
        } else {
            entity.visualState = nextVisualState;
            entity.visualTransitionSeconds = std::min(2.0f, entity.visualTransitionSeconds + dt);
        }
    }
    if (ambientSpawnInterval_ > 0.0f && entities_.size() < maxEntities_) {
        ambientSpawnElapsed_ += dt;
        if (ambientSpawnElapsed_ >= ambientSpawnInterval_) {
            ambientSpawnElapsed_ = std::fmod(ambientSpawnElapsed_, ambientSpawnInterval_);
            const std::size_t passiveCount = static_cast<std::size_t>(std::count_if(
                entities_.begin(), entities_.end(), [](const Entity& entity) {
                    return !entity.hostile;
                }));
            if (passiveCount < static_cast<std::size_t>(passiveEntityCap_)) {
                static constexpr std::array<int, 5> passiveKinds{{0, 1, 2, 3, 6}};
                const std::uint32_t sequence = ambientSpawnSequence_++;
                const float angle = static_cast<float>(sequence) * 2.39996323f;
                const Vec3 spawnAnchor{
                    player.position.x + std::cos(angle) * ambientSpawnDistance_,
                    player.position.y,
                    player.position.z + std::sin(angle) * ambientSpawnDistance_
                };
                const int kind = passiveKinds[static_cast<std::size_t>(sequence % passiveKinds.size())];
                SpawnEntity(spawnAnchor, kind, world);
            }
        }
    }
}

void EntitySystem::AppendMesh(std::vector<WorldVertex>& output, const CameraFrustum* frustum) const {
    for (const HitParticle& particle : hitParticles_) {
        const float fade = std::clamp(1.0f - particle.age / 0.32f, 0.0f, 1.0f);
        const std::array<float,3> color{{0.90f,0.20f+0.30f*fade,0.12f}};
        AppendEntityBoxAnimated(output,particle.position,{0.0f,0.0f,0.0f},
            {0.035f,0.035f,0.035f},color,{0.0f,0.0f,0.0f},
            {particle.age*7.0f,particle.age*9.0f,particle.age*5.0f});
    }
    AppendLegacyMesh(output, frustum, -1);
}

void EntitySystem::AppendLegacyMesh(std::vector<WorldVertex>& output,
                                    const CameraFrustum* frustum,
                                    int excludedKind) const {
    for (const Entity& entity : entities_) {
        if (excludedKind >= 0 && entity.kind == excludedKind) continue;
        if (frustum != nullptr && !frustum->IntersectsAabb(
                entity.position.x-0.85f,entity.position.y-0.10f,entity.position.z-0.85f,
                entity.position.x+0.85f,entity.position.y+2.15f,entity.position.z+0.85f)) continue;
        MfEntityPose pose{};
        minefade_entity_compute_pose(entity.kind, entity.phase, animationTime_,
                                     static_cast<std::uint8_t>(entity.behavior), animationQuality_,
                                     animationsEnabled_ ? 1u : 0u, &pose);
        if (contactShadows_)
            AppendContactShadow(output,
                {entity.position.x, entity.position.y - 0.98f, entity.position.z},
                0.55f, 0.42f, 0.78f);

        const float bob = pose.body_bob;
        const float eyeOpen = std::max(0.08f, 1.0f - pose.eyelid * 0.94f);
        const float earIdle = animationsEnabled_
            ? std::sin(animationTime_ * 2.15f + entity.phase) * 0.075f : 0.0f;
        const float tailIdle = animationsEnabled_
            ? std::sin(animationTime_ * 1.7f + entity.phase * 1.3f) * 0.12f : 0.0f;
        if (entity.kind == 0) {
            const std::array<float, 3> wool{0.91f, 0.88f, 0.78f};
            const std::array<float, 3> face{0.63f, 0.47f, 0.37f};
            const std::array<float, 3> hoof{0.28f, 0.24f, 0.21f};
            AppendEntityBoxAnimatedFacing(output, entity.position, kPi * 0.5f - entity.yaw, {0.0f,0.58f+bob,0.0f},
                {0.48f,0.38f,0.64f}, wool, {0.0f,0.58f,0.0f}, {0.0f,0.0f,0.0f});
            AppendEntityBoxAnimatedFacing(output, entity.position, entity.yaw, {0.0f,0.73f+bob,0.64f},
                {0.24f,0.25f,0.24f}, face, {0.0f,0.74f,0.54f}, {pose.head_pitch,pose.head_yaw,0.0f});
            const std::array<Vec3,4> legs{{
                {-0.27f,0.22f,-0.34f},{0.27f,0.22f,-0.34f},
                {-0.27f,0.22f,0.36f},{0.27f,0.22f,0.36f}}};
            const std::array<float,4> swings{{pose.front_left_leg_pitch,pose.front_right_leg_pitch,
                                               pose.rear_left_leg_pitch,pose.rear_right_leg_pitch}};
            for (std::size_t i=0;i<legs.size();++i) {
                const Vec3& c=legs[i];
                AppendEntityBoxAnimatedFacing(output,entity.position,kPi * 0.5f - entity.yaw,
                    {c.x,c.y+bob,c.z},{0.10f,0.24f,0.11f},hoof,
                    {c.x,0.43f,c.z},{swings[i],0.0f,0.0f});
            }
            const std::array<float,3> eye{0.12f,0.10f,0.08f};
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{-0.13f,0.79f+bob,0.855f},
                {0.035f,0.045f*eyeOpen,0.028f},eye,{0.0f,0.74f,0.54f},{pose.head_pitch,0.0f,0.0f});
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.13f,0.79f+bob,0.855f},
                {0.035f,0.045f,0.028f},eye,{0.0f,0.74f,0.54f},{pose.head_pitch,0.0f,0.0f});
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,0.62f+bob,0.87f},
                {0.12f,0.08f,0.045f},face,{0.0f,0.74f,0.54f},{pose.head_pitch,0.0f,0.0f});
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,0.70f+bob,-0.71f},
                {0.055f,0.07f,0.15f},wool,{0.0f,0.70f,-0.56f},{0.0f,pose.tail_yaw+tailIdle,0.0f});
            // Low-poly ears and nose give the sheep a more recognisable face.
            for (float side : {-1.0f,1.0f}) {
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.27f,0.84f+bob,0.66f},
                    {0.10f,0.075f,0.16f},face,{0.0f,0.74f,0.54f},
                    {0.0f,0.0f,side*earIdle});
            }
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,0.60f+bob,0.915f},
                {0.07f,0.045f,0.025f},{0.33f,0.25f,0.22f},
                {0.0f,0.74f,0.54f},{pose.head_pitch,0.0f,0.0f});
        } else if (entity.kind == 1) {
            const std::array<float,3> hide{0.83f,0.80f,0.70f};
            const std::array<float,3> patch{0.23f,0.20f,0.19f};
            const std::array<float,3> muzzle{0.66f,0.47f,0.39f};
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,0.66f+bob,0.0f},
                {0.54f,0.43f,0.72f},hide,{0.0f,0.66f,0.0f},{0.0f,0.0f,0.0f});
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{-0.25f,0.79f+bob,-0.10f},
                {0.17f,0.22f,0.18f},patch,{0.0f,0.66f,0.0f},{0.0f,0.0f,0.0f});
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.20f,0.54f+bob,0.18f},
                {0.16f,0.18f,0.19f},patch,{0.0f,0.66f,0.0f},{0.0f,0.0f,0.0f});
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,0.80f+bob,0.72f},
                {0.29f,0.29f,0.27f},hide,{0.0f,0.82f,0.64f},{pose.head_pitch,0.0f,0.0f});
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,0.62f+bob,0.97f},
                {0.20f,0.13f,0.12f},muzzle,{0.0f,0.82f,0.64f},{pose.head_pitch,0.0f,0.0f});
            const std::array<Vec3,4> legs{{
                {-0.34f,0.22f,-0.42f},{0.34f,0.22f,-0.42f},
                {-0.34f,0.22f,0.42f},{0.34f,0.22f,0.42f}}};
            const std::array<float,4> swings{{pose.front_left_leg_pitch,pose.front_right_leg_pitch,
                                               pose.rear_left_leg_pitch,pose.rear_right_leg_pitch}};
            for (std::size_t i=0;i<legs.size();++i) {
                const Vec3& c=legs[i];
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,
                    {c.x,c.y+bob,c.z},{0.11f,0.25f,0.11f},patch,
                    {c.x,0.47f,c.z},{swings[i],0.0f,0.0f});
            }
            const std::array<float,3> eye{0.10f,0.08f,0.07f};
            const std::array<float,3> horn{0.88f,0.82f,0.67f};
            for (float side : {-1.0f,1.0f}) {
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.17f,0.88f+bob,0.94f},
                    {0.04f,0.05f*eyeOpen,0.028f},eye,{0.0f,0.82f,0.64f},{pose.head_pitch,0.0f,0.0f});
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.22f,1.13f+bob,0.68f},
                    {0.065f,0.15f,0.065f},horn,{0.0f,0.82f,0.64f},{pose.head_pitch,0.0f,0.0f});
            }
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,0.70f+bob,-0.73f},
                {0.045f,0.06f,0.20f},hide,{0.0f,0.70f,-0.55f},{0.0f,pose.tail_yaw+tailIdle,0.0f});
            // The cow gains small flicking ears, nostrils and a soft underside silhouette.
            for (float side : {-1.0f,1.0f}) {
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.31f,0.94f+bob,0.67f},
                    {0.13f,0.075f,0.18f},hide,{0.0f,0.82f,0.64f},
                    {0.0f,0.0f,side*earIdle});
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.105f,0.61f+bob,1.085f},
                    {0.035f,0.045f,0.018f},{0.22f,0.15f,0.13f},
                    {0.0f,0.82f,0.64f},{pose.head_pitch,0.0f,0.0f});
            }
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,0.29f+bob,0.23f},
                {0.22f,0.12f,0.20f},{0.68f,0.52f,0.48f},
                {0.0f,0.42f,0.23f},{tailIdle*0.12f,0.0f,0.0f});
        } else if (entity.kind == 2) {
            const std::array<float,3> feather{0.89f,0.85f,0.75f};
            const std::array<float,3> beak{0.91f,0.60f,0.18f};
            const std::array<float,3> foot{0.80f,0.49f,0.15f};
            const std::array<float,3> wing{0.70f,0.66f,0.57f};
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,0.39f+bob,0.0f},
                {0.34f,0.30f,0.42f},feather,{0.0f,0.39f,0.0f},{0.0f,0.0f,0.0f});
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,0.69f+bob,0.36f},
                {0.20f,0.20f,0.20f},feather,{0.0f,0.69f,0.36f},{pose.head_pitch,pose.head_yaw,0.0f});
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,0.61f+bob,0.59f},
                {0.11f,0.07f,0.10f},beak,{0.0f,0.69f,0.36f},{pose.head_pitch,0.0f,0.0f});
            for (float side : {-1.0f,1.0f}) {
                const float legPitch = side < 0.0f ? pose.front_left_leg_pitch : pose.front_right_leg_pitch;
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.13f,0.12f+bob,0.0f},
                    {0.045f,0.13f,0.045f},foot,{side*0.13f,0.25f,0.0f},{legPitch,0.0f,0.0f});
            }
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{-0.27f,0.40f+bob,-0.03f},
                {0.13f,0.11f,0.31f},wing,{-0.14f,0.40f,-0.03f},{0.0f,0.0f,pose.left_wing_roll});
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.27f,0.40f+bob,-0.03f},
                {0.13f,0.11f,0.31f},wing,{0.14f,0.40f,-0.03f},{0.0f,0.0f,pose.right_wing_roll});
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,0.36f+bob,-0.47f},
                {0.12f,0.09f,0.24f},feather,{0.0f,0.36f,-0.25f},{0.0f,pose.tail_yaw+tailIdle,0.0f});
            // Three small tail feathers and a subtle crest keep the bird animated
            // even between wing movements and give it a less block-like profile.
            for (float side : {-1.0f,0.0f,1.0f}) {
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.095f,0.39f+bob,-0.67f},
                    {0.055f,0.055f,0.18f},feather,{side*0.06f,0.39f,-0.50f},
                    {tailIdle*0.18f,pose.tail_yaw+side*0.08f,0.0f});
            }
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,0.92f+bob,0.30f},
                {0.08f,0.12f,0.08f},{0.78f,0.44f,0.29f},
                {0.0f,0.69f,0.36f},{pose.head_pitch*0.5f,pose.head_yaw,0.0f});
            const std::array<float,3> eye{0.12f,0.09f,0.05f};
            for (float side : {-1.0f,1.0f}) {
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.12f,0.73f+bob,0.52f},
                    {0.035f,0.04f*eyeOpen,0.025f},eye,{0.0f,0.69f,0.36f},{pose.head_pitch,pose.head_yaw,0.0f});
            }
        } else if (entity.kind == 3) {
            // Pig: wider pink body, four articulated legs, short snout and curled tail.
            const std::array<float,3> pink{0.84f,0.50f,0.52f};
            const std::array<float,3> pale{0.96f,0.69f,0.70f};
            const std::array<float,3> hoof{0.30f,0.22f,0.23f};
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,0.60f+bob,0.0f},
                {0.49f,0.38f,0.63f},pink,{0.0f,0.60f,0.0f},{0.0f,0.0f,0.0f});
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,0.77f+bob,0.60f},
                {0.26f,0.24f,0.25f},pink,{0.0f,0.77f,0.52f},{pose.head_pitch,pose.head_yaw,0.0f});
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,0.67f+bob,0.87f},
                {0.18f,0.13f,0.10f},pale,{0.0f,0.77f,0.52f},{pose.head_pitch,pose.head_yaw,0.0f});
            const std::array<Vec3,4> legs{{
                {-0.29f,0.20f,-0.36f},{0.29f,0.20f,-0.36f},
                {-0.29f,0.20f,0.36f},{0.29f,0.20f,0.36f}}};
            const std::array<float,4> swings{{pose.front_left_leg_pitch,pose.front_right_leg_pitch,
                                               pose.rear_left_leg_pitch,pose.rear_right_leg_pitch}};
            for (std::size_t i=0;i<legs.size();++i) {
                const Vec3& c=legs[i];
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{c.x,c.y+bob,c.z},
                    {0.105f,0.22f,0.11f},hoof,{c.x,0.40f,c.z},{swings[i],0.0f,0.0f});
            }
            const std::array<float,3> eye{0.12f,0.08f,0.075f};
            for (float side : {-1.0f,1.0f}) {
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.16f,0.82f+bob,0.80f},
                    {0.035f,0.04f*eyeOpen,0.025f},eye,{0.0f,0.77f,0.52f},{pose.head_pitch,0.0f,0.0f});
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.18f,1.02f+bob,0.57f},
                    {0.075f,0.11f,0.09f},pink,{0.0f,0.77f,0.52f},{0.0f,0.0f,side*earIdle});
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.075f,0.66f+bob,0.965f},
                    {0.025f,0.035f,0.018f},{0.45f,0.21f,0.24f},
                    {0.0f,0.77f,0.52f},{pose.head_pitch,0.0f,0.0f});
            }
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,0.55f+bob,-0.69f},
                {0.045f,0.065f,0.16f},pale,{0.0f,0.56f,-0.55f},
                {0.0f,pose.tail_yaw+tailIdle,tailIdle*0.45f});
        } else if (entity.kind == 4) {
            // Zombie humanoid: green skin, blue tunic and an unmistakable raised-arm pose.
            const std::array<float,3> skin{0.26f,0.48f,0.27f};
            const std::array<float,3> skinLight{0.39f,0.62f,0.34f};
            const std::array<float,3> shirt{0.18f,0.40f,0.58f};
            const std::array<float,3> pants{0.16f,0.24f,0.36f};
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,1.04f+bob,0.0f},
                {0.29f,0.34f,0.17f},shirt,{0.0f,1.04f,0.0f},{0.0f,0.0f,0.0f});
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,1.58f+bob,0.025f},
                {0.235f,0.235f,0.22f},skin,{0.0f,1.58f,0.025f},{pose.head_pitch,pose.head_yaw,0.0f});
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,1.47f+bob,0.245f},
                {0.15f,0.045f,0.025f},skinLight,{0.0f,1.58f,0.025f},{pose.head_pitch,pose.head_yaw,0.0f});
            for (float side : {-1.0f,1.0f}) {
                const float armPitch = side < 0.0f ? pose.front_left_leg_pitch : pose.front_right_leg_pitch;
                const float legPitch = side < 0.0f ? pose.rear_left_leg_pitch : pose.rear_right_leg_pitch;
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.37f,1.24f+bob,0.0f},
                    {0.12f,0.31f,0.13f},shirt,{side*0.34f,1.43f,0.0f},{armPitch,0.0f,side*0.04f});
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.37f,0.90f+bob,0.015f},
                    {0.105f,0.11f,0.11f},skin,{side*0.34f,1.43f,0.0f},{armPitch,0.0f,0.0f});
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.15f,0.43f+bob,0.0f},
                    {0.13f,0.34f,0.14f},pants,{side*0.15f,0.77f,0.0f},{legPitch,0.0f,0.0f});
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.15f,0.12f+bob,0.06f},
                    {0.13f,0.10f,0.20f},{0.20f,0.16f,0.13f},
                    {side*0.15f,0.77f,0.0f},{legPitch,0.0f,0.0f});
            }
            const std::array<float,3> eye{0.78f,0.12f,0.10f};
            for (float side : {-1.0f,1.0f})
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.105f,1.60f+bob,0.245f},
                    {0.035f,0.04f*eyeOpen,0.022f},eye,{0.0f,1.58f,0.025f},{pose.head_pitch,pose.head_yaw,0.0f});
        } else if (entity.kind == 5) {
            // Skeleton: separated bone segments and a rib cage built from narrow voxel parts.
            const std::array<float,3> bone{0.82f,0.83f,0.76f};
            const std::array<float,3> shadowBone{0.48f,0.50f,0.48f};
            const std::array<float,3> dark{0.11f,0.13f,0.15f};
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,1.57f+bob,0.0f},
                {0.22f,0.22f,0.19f},bone,{0.0f,1.57f,0.0f},{pose.head_pitch,pose.head_yaw,0.0f});
            for (int rib=0;rib<3;++rib) {
                const float y=1.22f-static_cast<float>(rib)*0.13f+bob;
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,y,0.02f},
                    {0.22f,0.035f,0.12f},shadowBone,{0.0f,1.06f,0.0f},{0.0f,0.0f,0.0f});
            }
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,0.99f+bob,-0.02f},
                {0.10f,0.18f,0.10f},bone,{0.0f,1.06f,0.0f},{0.0f,0.0f,0.0f});
            for (float side : {-1.0f,1.0f}) {
                const float armPitch = side < 0.0f ? pose.front_left_leg_pitch : pose.front_right_leg_pitch;
                const float legPitch = side < 0.0f ? pose.rear_left_leg_pitch : pose.rear_right_leg_pitch;
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.29f,1.24f+bob,0.0f},
                    {0.055f,0.28f,0.06f},bone,{side*0.29f,1.48f,0.0f},{armPitch,0.0f,0.0f});
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.29f,0.88f+bob,0.0f},
                    {0.045f,0.16f,0.05f},bone,{side*0.29f,1.00f,0.0f},{armPitch,0.0f,0.0f});
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.13f,0.48f+bob,0.0f},
                    {0.06f,0.30f,0.07f},bone,{side*0.13f,0.78f,0.0f},{legPitch,0.0f,0.0f});
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.13f,0.14f+bob,0.06f},
                    {0.07f,0.08f,0.14f},shadowBone,{side*0.13f,0.78f,0.0f},{legPitch,0.0f,0.0f});
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.085f,1.60f+bob,0.19f},
                    {0.04f,0.045f*eyeOpen,0.025f},dark,{0.0f,1.57f,0.0f},{pose.head_pitch,pose.head_yaw,0.0f});
            }
        } else {
            // Rabbit: compact body, tall ears, strong hind legs and a springy idle hop.
            const std::array<float,3> dark{0.18f,0.13f,0.12f};
            const std::array<float,3> fur{0.78f,0.73f,0.65f};
            const std::array<float,3> innerEar{0.83f,0.47f,0.50f};
            const std::array<float,3> paw{0.67f,0.58f,0.53f};
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,0.38f+bob,0.0f},
                {0.28f,0.24f,0.38f},fur,{0.0f,0.38f,0.0f},{0.0f,0.0f,0.0f});
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,0.65f+bob,0.32f},
                {0.18f,0.18f,0.18f},fur,{0.0f,0.65f,0.32f},{pose.head_pitch,pose.head_yaw,0.0f});
            for (float side : {-1.0f,1.0f}) {
                const float pitch = side < 0.0f ? pose.front_left_leg_pitch : pose.front_right_leg_pitch;
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.12f,0.95f+bob,0.28f},
                    {0.065f,0.23f,0.075f},fur,{side*0.10f,0.69f,0.28f},{0.0f,0.0f,side*earIdle});
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.12f,0.95f+bob,0.36f},
                    {0.028f,0.16f,0.02f},innerEar,{side*0.10f,0.69f,0.28f},{0.0f,0.0f,side*earIdle});
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.12f,0.16f+bob,0.18f},
                    {0.07f,0.12f,0.07f},paw,{side*0.12f,0.28f,0.18f},{pitch,0.0f,0.0f});
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.18f,0.13f+bob,-0.22f},
                    {0.08f,0.13f,0.09f},paw,{side*0.18f,0.31f,-0.22f},{pitch,0.0f,0.0f});
                AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{side*0.09f,0.69f+bob,0.47f},
                    {0.03f,0.035f*eyeOpen,0.025f},dark,{0.0f,0.65f,0.32f},{pose.head_pitch,pose.head_yaw,0.0f});
            }
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,0.40f+bob,-0.41f},
                {0.09f,0.09f,0.10f},fur,{0.0f,0.40f,-0.32f},{0.0f,tailIdle,0.0f});
            AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw,{0.0f,0.56f+bob,0.49f},
                {0.05f,0.04f,0.035f},{0.80f,0.35f,0.42f},
                {0.0f,0.65f,0.32f},{pose.head_pitch,pose.head_yaw,0.0f});
        }
    }
}

void EnvironmentSystem::SetTimeOfDay(float value) {
    timeOfDay_ = std::fmod(std::clamp(value, 0.0f, 1.0f), 1.0f);
    const float sun = std::sin(timeOfDay_ * 2.0f * 3.14159265358979323846f);
    daylight_ = std::clamp(0.22f + std::max(0.0f, sun) * 0.78f, 0.16f, 1.0f);
}

void EnvironmentSystem::Update(float deltaSeconds) {
    const float dt = std::clamp(deltaSeconds, 0.0f, 0.25f);
    MfEnvironmentState state{timeOfDay_, daylight_};
    minefade_environment_update(&state, dt);
    timeOfDay_ = state.time_of_day;
    daylight_ = state.daylight;

    weatherClock_ += dt;
    weatherChangeTimer_ -= dt;
    lightningVisibleSeconds_ = std::max(0.0f, lightningVisibleSeconds_ - dt);
    lightningFlash_ = std::max(0.0f, lightningFlash_ - dt * 4.8f);
    if (weatherChangeTimer_ <= 0.0f) {
        // Xorshift keeps the weather independent from entity/world generation.
        weatherSeed_ ^= weatherSeed_ << 13u;
        weatherSeed_ ^= weatherSeed_ >> 17u;
        weatherSeed_ ^= weatherSeed_ << 5u;
        const std::uint32_t roll = weatherSeed_ % 100u;
        weatherState_ = roll < 52u ? 0u : (roll < 78u ? 1u : (roll < 94u ? 2u : 3u));
        weatherChangeTimer_ = 120.0f + static_cast<float>((weatherSeed_ >> 8u) % 181u);
        if (weatherState_ == 3u) lightningCountdown_ = 7.0f + static_cast<float>((weatherSeed_ >> 16u) % 12u);
    }
    if (weatherState_ == 3u) {
        lightningCountdown_ -= dt;
        if (lightningCountdown_ <= 0.0f) {
            lightningVisibleSeconds_ = 0.34f;
            lightningFlash_ = 1.0f;
            thunderEventPending_ = true;
            weatherSeed_ ^= weatherSeed_ << 13u;
            weatherSeed_ ^= weatherSeed_ >> 17u;
            weatherSeed_ ^= weatherSeed_ << 5u;
            lightningCountdown_ = 8.0f + static_cast<float>(weatherSeed_ % 15u);
        }
    } else {
        lightningVisibleSeconds_ = 0.0f;
        lightningFlash_ = 0.0f;
    }
}

float EnvironmentSystem::CloudCoverage() const {
    switch (weatherState_) {
        case 1u: return 0.48f;
        case 2u: return 0.72f;
        case 3u: return 0.94f;
        default: return 0.12f;
    }
}

std::array<float, 3> EnvironmentSystem::SkyColor() const {
    const MfEnvironmentState state{timeOfDay_, daylight_};
    std::array<float,3> colour{};
    minefade_environment_sky_color(&state, colour.data());
    const float coverage = CloudCoverage();
    const float shade = 1.0f - coverage * (IsStorming() ? 0.40f : 0.28f);
    const float sunAltitude = std::sin(timeOfDay_ * 2.0f * 3.14159265358979323846f);
    const float horizon = std::clamp(1.0f - std::abs(sunAltitude) * 2.3f, 0.0f, 1.0f);
    const std::array<float,3> twilight{{0.94f, 0.39f, 0.24f}};
    const std::array<float,3> night{{0.012f, 0.020f, 0.052f}};
    const float twilightBlend = horizon * daylight_ * (1.0f - coverage * 0.25f);
    for (std::size_t channel = 0; channel < colour.size(); ++channel) {
        colour[channel] = (colour[channel] * (1.0f - twilightBlend) +
                           twilight[channel] * twilightBlend) * shade;
        colour[channel] = colour[channel] * (0.82f + daylight_ * 0.18f) +
                          night[channel] * (1.0f - daylight_) * (1.0f - channel * 0.10f);
        colour[channel] += (1.0f - colour[channel]) * lightningFlash_ * 0.82f;
        colour[channel] = std::clamp(colour[channel], 0.0f, 1.0f);
    }
    return colour;
}

std::array<float, 3> EnvironmentSystem::SunDirection() const {
    const MfEnvironmentState state{timeOfDay_, daylight_};
    std::array<float,3> direction{};
    minefade_environment_sun_direction(&state, direction.data());
    return direction;
}

} // namespace minefade
