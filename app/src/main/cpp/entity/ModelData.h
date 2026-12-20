#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace minefade {

struct ModelVec3 {
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};
};

struct ModelQuaternion {
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};
    float w{1.0f};
};

struct ModelBone {
    std::string name;
    std::uint32_t parentIndex{0xFFFFFFFFu};
    ModelVec3 pivot{};
    ModelVec3 bindRotationDegrees{};
};

struct ModelCube {
    std::uint32_t boneIndex{0};
    std::uint32_t materialIndex{0};
    ModelVec3 origin{};
    ModelVec3 size{};
    ModelVec3 pivot{};
    ModelVec3 rotationDegrees{};
    std::array<std::array<float, 4>, 6> faceUv{};
    std::array<std::uint8_t, 24> faceColors{};
};

struct ModelMaterial {
    std::string name;
    std::string texturePath;
    std::uint32_t flags{0};
    std::array<float, 4> baseColor{{1.0f, 1.0f, 1.0f, 1.0f}};
};

struct ModelLocator {
    std::string name;
    std::uint32_t boneIndex{0};
    ModelVec3 position{};
};

struct ModelKeyframe {
    float time{0.0f};
    ModelVec3 translation{};
    ModelQuaternion rotation{};
    ModelVec3 scale{1.0f, 1.0f, 1.0f};
};

struct ModelTrack {
    std::uint32_t clipIndex{0};
    std::uint32_t boneIndex{0};
    std::vector<ModelKeyframe> keyframes;
};

enum class AnimationPlaybackMode : std::uint8_t {
    Loop = 0, Once = 1, Hold = 2
};

enum class AnimationLayer : std::uint8_t {
    Base = 0, LowerBody = 1, UpperBody = 2, Additive = 3
};

struct ModelAnimationClip {
    std::string name;
    bool loop{false}; // Retained for v1 compatibility.
    float duration{0.0f};
    std::uint32_t firstTrack{0};
    std::uint32_t trackCount{0};
    AnimationPlaybackMode playbackMode{AnimationPlaybackMode::Once};
    AnimationLayer layer{AnimationLayer::Base};
    std::int16_t priority{0};
    std::uint32_t boneMaskIndex{0xFFFFFFFFu};
    float blendIn{0.15f};
    float blendOut{0.15f};
};

struct ModelBoneMask {
    std::string name;
    std::vector<std::uint32_t> boneIndices;
};

struct ModelAnimationEvent {
    std::uint32_t clipIndex{0};
    float time{0.0f};
    std::string name;
};

struct ModelAnimationTransition {
    std::uint32_t fromClip{0};
    std::uint32_t toClip{0};
    float duration{0.15f};
};

enum class AnimationCondition : std::uint32_t {
    Idle = 0, Moving = 1, Eating = 2, Running = 3, Sprinting = 4,
    Jumping = 5, Falling = 6, Landing = 7, Attacking = 8,
    Blocking = 9, Dodging = 10, Damage = 11, Stunned = 12, Dead = 13
};

struct ModelAnimationState {
    std::string name;
    std::uint32_t clipIndex{0};
    AnimationCondition condition{AnimationCondition::Idle};
    float blendDuration{0.15f};
};

struct ModelData {
    std::uint16_t versionMajor{0};
    std::uint16_t versionMinor{0};
    ModelVec3 boundsMin{};
    ModelVec3 boundsMax{};
    std::vector<ModelBone> bones;
    std::vector<ModelCube> cubes;
    std::vector<ModelMaterial> materials;
    std::vector<ModelLocator> locators;
    std::vector<ModelAnimationClip> clips;
    std::vector<ModelTrack> tracks;
    std::vector<ModelAnimationState> states;
    std::vector<ModelBoneMask> boneMasks;
    std::vector<ModelAnimationEvent> animationEvents;
    std::vector<ModelAnimationTransition> transitions;
};

} // namespace minefade
